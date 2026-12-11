#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "runtime/kernel/scheduler.hpp"
#include "runtime/kernel/kthread.hpp"

namespace fab {
namespace kern {
namespace {

struct Rec {
  KThread* kt = nullptr;
  std::unique_ptr<KThread> owned;
  std::condition_variable cv;
  bool granted = false;
  bool blocked = false;
  bool finished = false;
  uint64_t seq = 0;
};

std::mutex g_mu;
std::unordered_map<KThread*, std::unique_ptr<Rec>> g_recs;
std::vector<KThread*> g_ready;
KThread* g_running = nullptr;
uint64_t g_seq = 0;
uint32_t g_next_id = 1;

thread_local KThread* tl_current = nullptr;
thread_local std::chrono::steady_clock::time_point tl_slice_start;

Rec& ensure_rec_locked(KThread* t);
void enqueue_ready_locked(KThread* t);
std::size_t pick_best_locked();
void grant_next_locked();
void hand_off_locked(Rec& r, bool save_fp);
void resume_locked(std::unique_lock<std::mutex>& lk, Rec& r);

}}}  // namespace fab::kern::<anonymous>

namespace fab::kern {
namespace {

Rec& ensure_rec_locked(KThread* t) {
    auto it = g_recs.find(t);
    if (it == g_recs.end() || !it->second) {
        auto rec = std::make_unique<Rec>();
        rec->kt = t;
        Rec& r = *rec;
        g_recs[t] = std::move(rec);
        return r;
    }
    return *it->second;
}

void enqueue_ready_locked(KThread* t) {
    auto it = g_recs.find(t);
    if (it == g_recs.end() || !it->second) {
        return;
    }
    Rec& r = *it->second;
    r.seq = ++g_seq;
    g_ready.push_back(t);
}

std::size_t pick_best_locked() {
    std::size_t best = 0;
    KThread* best_kt = g_ready[best];
    const Rec* best_rec = nullptr;

    auto it = g_recs.find(best_kt);
    if (it != g_recs.end()) best_rec = it->second.get();

    for (std::size_t i = 1; i < g_ready.size(); ++i) {
        KThread* kt = g_ready[i];
        const Rec* rec = nullptr;
        auto jt = g_recs.find(kt);
        if (jt != g_recs.end()) rec = jt->second.get();

        bool better = false;
        if (best_rec == nullptr && rec != nullptr) {
            better = true;                       // prefer a thread we can actually rank
        } else if (rec != nullptr && best_rec != nullptr) {
            if (kt->priority != best_kt->priority) {
                better = kt->priority < best_kt->priority;   // lower value wins
            } else {
                better = rec->seq < best_rec->seq;           // FIFO tie-break
            }
        }

        if (better) {
            best = i;
            best_kt = kt;
            best_rec = rec;
        }
    }
    return best;
}

void grant_next_locked()
{
    if (g_running != nullptr || g_ready.empty()) {
        return;
    }

    const std::size_t idx = pick_best_locked();
    KThread* t = g_ready[idx];
    g_ready.erase(g_ready.begin() + static_cast<std::ptrdiff_t>(idx));

    g_running = t;

    auto it = g_recs.find(t);
    if (it == g_recs.end()) {
        return;
    }

    Rec& r = *it->second;
    r.granted = true;
    r.cv.notify_one();
}

void hand_off_locked(Rec& r, bool save_fp)
{
    if (save_fp && r.kt != nullptr) {
        r.kt->mxcsr = kthread_capture_fp_env();
    }

    if (g_running == r.kt) {
        g_running = nullptr;
    }

    grant_next_locked();
}

void resume_locked(std::unique_lock<std::mutex>& lk, Rec& r)
{
    r.cv.wait(lk, [&r] { return r.granted; });

    r.granted = false;

    kthread_restore_fp_env(r.kt->mxcsr);
    r.kt->ctx.excl_valid = 0;

    tl_current      = r.kt;
    tl_slice_start  = std::chrono::steady_clock::now();
}

}  // namespace
}  // namespace fab::kern

namespace fab::kern {

Scheduler& Scheduler::get()
{
    static Scheduler instance;
    return instance;
}

KThread* Scheduler::current()
{
    return tl_current;
}

void Scheduler::reset_for_tests()
{
    std::lock_guard<std::mutex> lk(g_mu);
    g_ready.clear();
    g_running = nullptr;
    g_seq = 0;
    g_next_id = 1;
    g_recs.clear();
    tl_current = nullptr;
}

void Scheduler::adopt_current(KThread* t)
{
    std::unique_lock<std::mutex> lk(g_mu);
    Rec& r = ensure_rec_locked(t);
    enqueue_ready_locked(t);
    grant_next_locked();
    resume_locked(lk, r);
}

void Scheduler::block_current()
{
    KThread* t = tl_current;
    std::unique_lock<std::mutex> lk(g_mu);
    Rec& r = *g_recs[t];
    r.blocked = true;
    hand_off_locked(r, true);
    resume_locked(lk, r);
}

void Scheduler::wake(KThread* t)
{
    std::lock_guard<std::mutex> lk(g_mu);
    auto it = g_recs.find(t);
    if (it == g_recs.end() || !it->second->blocked) return;
    it->second->blocked = false;
    enqueue_ready_locked(t);
    grant_next_locked();
}

void Scheduler::yield() {
    KThread* t = tl_current;
    if (t == nullptr) return;

    std::unique_lock<std::mutex> lk(g_mu);

    if (g_ready.empty()) return;

    auto best = std::min_element(
        g_ready.begin(), g_ready.end(),
        [](KThread* a, KThread* b) { return a->priority < b->priority; });

    if (best == g_ready.end()) return;                 // defensive: nothing ready
    if ((*best)->priority > t->priority) return;       // only lower-priority threads are ready

    Rec& r = *g_recs[t];
    enqueue_ready_locked(t);
    hand_off_locked(r, true);
    resume_locked(lk, r);
}

void Scheduler::safe_point() {
    KThread* t = tl_current;
    if (t == nullptr) return;                          // no guest thread registered: no-op

    const auto now = std::chrono::steady_clock::now();
    if (now - tl_slice_start < std::chrono::milliseconds(2)) return;

    std::unique_lock<std::mutex> lk(g_mu);

    tl_slice_start = std::chrono::steady_clock::now();

    if (g_ready.empty()) return;

    auto best = std::min_element(
        g_ready.begin(), g_ready.end(),
        [](KThread* a, KThread* b) { return a->priority < b->priority; });

    if (best == g_ready.end()) return;                 // defensive: nothing ready
    if ((*best)->priority > t->priority) return;       // only lower-priority threads are ready

    Rec& r = *g_recs[t];
    enqueue_ready_locked(t);
    hand_off_locked(r, true);
    resume_locked(lk, r);
}

void Scheduler::exit_current()
{
    KThread* t = tl_current;
    if (t == nullptr) return;

    std::unique_lock<std::mutex> lk(g_mu);
    Rec& r = *g_recs[t];
    r.finished = true;
    tl_current = nullptr;
    hand_off_locked(r, false);
}

KThread* Scheduler::spawn(int32_t prio, int processor, std::function<void(KThread*)> body)
{
    KThread* kt = nullptr;
    {
        std::unique_lock<std::mutex> lk(g_mu);

        auto owned = std::make_unique<KThread>();
        owned->id         = g_next_id++;
        owned->priority   = prio;
        owned->processor  = processor;
        owned->ctx        = CPUContext{};
        owned->mxcsr      = kthread_capture_fp_env();

        kt = owned.get();

        Rec& r = ensure_rec_locked(kt);
        r.owned = std::move(owned);

        enqueue_ready_locked(kt);
        grant_next_locked();
    }

    std::thread([kt, body]() {
        {
            std::unique_lock<std::mutex> lk(g_mu);
            resume_locked(lk, *g_recs[kt]);
        }
        body(kt);
        Scheduler::get().exit_current();
    }).detach();

    return kt;
}

}  // namespace fab::kern

extern "C" CPUContext* fab_current_ctx()
{
    if (fab::kern::tl_current == nullptr) return nullptr;
    return &fab::kern::tl_current->ctx;
}
