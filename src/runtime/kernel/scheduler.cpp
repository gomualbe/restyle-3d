#include <algorithm>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "runtime/kernel/scheduler.hpp"
#include "runtime/kernel/kthread.hpp"

namespace fab::kern {
namespace {

struct Rec {
  KThread* kt = nullptr;
  std::unique_ptr<KThread> owned;
  std::condition_variable cv;
  bool granted = false;
  bool blocked = false;
  bool finished = false;
  uint64_t seq = 0;
  bool pending = false;
  uint32_t pending_reason = 0;
  uint32_t wake_reason = 0;
  bool rotation_logged = false;
};

SchedulerLogFn g_sched_log = nullptr;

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
void rotate_if_eligible_locked(std::unique_lock<std::mutex>& lk, KThread* t, bool timed);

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

void rotate_if_eligible_locked(std::unique_lock<std::mutex>& lk, KThread* t, bool timed) {
  if (g_ready.empty()) {
    return;
  }

  int best = g_ready.front()->priority;
  for (const KThread* cand : g_ready) {
    if (cand->priority < best) {
      best = cand->priority;
    }
  }

  // Lower value == higher priority: rotate when some ready thread has equal or higher
  // priority (a lower or equal value); never hand the slot to a less important thread.
  if (best > t->priority) {
    return;
  }

  auto it = g_recs.find(t);
  assert(it != g_recs.end() && "thread has no record");
  if (it == g_recs.end()) {
    return;
  }
  Rec& rec = *it->second;

  if (timed && !rec.rotation_logged) {
    rec.rotation_logged = true;
    char buf[96];
    std::snprintf(buf, sizeof(buf),
                  "SCHED thread %u first time-slice rotation (priority 0x%02X)",
                  static_cast<unsigned>(t->id),
                  static_cast<unsigned>(t->priority));
    if (g_sched_log != nullptr) g_sched_log(std::string(buf));
  }

  enqueue_ready_locked(t);
  hand_off_locked(rec, true);
  resume_locked(lk, rec);
}

void wake_locked_impl(KThread* t, uint32_t reason) {
    auto it = g_recs.find(t);
    if (it == g_recs.end()) return;

    Rec& rec = *it->second;

    if (rec.blocked) {
        rec.blocked = false;
        rec.wake_reason = reason;
        enqueue_ready_locked(t);
        grant_next_locked();
    } else {
        rec.pending = true;
        rec.pending_reason = reason;
    }
}

}  // namespace

void set_scheduler_log(SchedulerLogFn fn) { g_sched_log = fn; }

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

void Scheduler::wake_locked(KThread* t, uint32_t reason)
{
    wake_locked_impl(t, reason);
}

void Scheduler::wake(KThread* t, uint32_t reason)
{
    std::lock_guard<std::mutex> lk(g_mu);
    wake_locked_impl(t, reason);
}

void Scheduler::with_kernel_lock(const std::function<void()>& fn)
{
    std::lock_guard<std::mutex> lk(g_mu);
    fn();
}

void Scheduler::clear_exclusive_monitors() {
    std::lock_guard<std::mutex> lk(g_mu);
    for (auto& kv : g_recs) {
        const auto& up = kv.second;
        if (!up) continue;
        Rec* rec = up.get();
        if (!rec || !rec->kt) continue;
        rec->kt->ctx.excl_valid = 0;
    }
}

bool Scheduler::has_pending_wake_for_tests() {
    std::lock_guard<std::mutex> lk(g_mu);
    KThread* kt = tl_current;
    if (!kt) return false;
    auto it = g_recs.find(kt);
    if (it == g_recs.end()) return false;
    const Rec* rec = it->second.get();
    if (!rec) return false;
    return rec->pending;
}

void Scheduler::adopt_current(KThread* t)
{
    assert(t != nullptr);
    t->mxcsr = kthread_capture_fp_env();

    std::unique_lock<std::mutex> lk(g_mu);
    Rec& r = ensure_rec_locked(t);
    enqueue_ready_locked(t);
    grant_next_locked();
    resume_locked(lk, r);
}

uint32_t Scheduler::block_current()
{
    KThread* t = tl_current;
    if (t == nullptr) {
        assert(false && "block_current called from non-guest context");
        return 0;
    }

    std::unique_lock<std::mutex> lk(g_mu);

    auto it = g_recs.find(t);
    assert(it != g_recs.end() && "no Rec for current thread");
    if (it == g_recs.end()) {
        return 0;
    }

    Rec& rec = *it->second;

    if (rec.pending) {
        rec.pending = false;
        return rec.pending_reason;
    }

    rec.blocked = true;
    hand_off_locked(rec, true);
    resume_locked(lk, rec);
    return rec.wake_reason;
}

void Scheduler::yield()
{
    KThread* t = tl_current;
    if (t == nullptr) return;

    std::unique_lock<std::mutex> lk(g_mu);
    rotate_if_eligible_locked(lk, t, false);
}

void Scheduler::safe_point()
{
    KThread* t = tl_current;
    if (t == nullptr) return;  // no guest thread registered: no-op

    if (std::chrono::steady_clock::now() - tl_slice_start < std::chrono::milliseconds(2))
        return;

    std::unique_lock<std::mutex> lk(g_mu);
    tl_slice_start = std::chrono::steady_clock::now();
    rotate_if_eligible_locked(lk, t, true);
}

void Scheduler::exit_current()
{
    KThread* t = tl_current;
    if (t == nullptr) return;

    std::unique_lock<std::mutex> lk(g_mu);

    auto it = g_recs.find(t);
    assert(it != g_recs.end());
    if (it == g_recs.end()) return;

    Rec& rec = *it->second;
    rec.finished = true;
    tl_current = nullptr;
    hand_off_locked(rec, false);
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
