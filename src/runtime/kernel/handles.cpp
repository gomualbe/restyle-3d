#include "runtime/kernel/handles.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "fabstyle/mem.h"
#include "runtime/kernel/scheduler.hpp"

namespace fab::kern {
namespace {

std::unordered_map<KThread*, WaitRecord*> g_current_wait;
uint64_t g_gen_counter = 0;
uint64_t g_seq_counter = 0;

// Wait timeouts (is_timer false) carry the wait generation; KTimer entries hold a weak reference so a destroyed timer is simply skipped.
struct TimerEntry { bool is_timer = false; KThread* thread = nullptr; std::weak_ptr<KTimer> timer; uint64_t gen = 0; int64_t period_ns = 0; };

std::multimap<std::chrono::steady_clock::time_point, TimerEntry> g_timers;

std::thread g_timer_thread;
std::atomic<bool> g_timer_running{false};

// Guards start/stop of the timer thread only; never taken while holding the kernel lock.
std::mutex g_timer_ctl;

// Wakes the timer thread when the earliest deadline may have changed. g_timer_seq is bumped under g_timer_cv_mu.
std::mutex g_timer_cv_mu;
std::condition_variable g_timer_cv;
uint64_t g_timer_seq = 0;

HandleTable g_table;

// Set only while signal_and_yield() runs its single kernel-lock section: receives the best (lowest) priority value of any thread woken during that section.
int32_t* g_woken_best = nullptr;

}  // namespace

namespace {
std::mutex g_thread_obj_mu;
std::map<KThread*, std::shared_ptr<KThreadObject>> g_thread_objs;
}  // namespace

std::shared_ptr<KThreadObject> thread_object_for(KThread* t) {
    std::lock_guard<std::mutex> lock(g_thread_obj_mu);
    auto it = g_thread_objs.find(t);
    if (it != g_thread_objs.end()) return it->second;
    auto obj = std::make_shared<KThreadObject>(t);
    g_thread_objs.emplace(t, obj);
    return obj;
}

void clear_thread_objects() {
    std::lock_guard<std::mutex> lock(g_thread_obj_mu);
    g_thread_objs.clear();
}

uint32_t HandleTable::add(std::shared_ptr<KObject> obj) {
    std::lock_guard<std::mutex> g(mu_);
    uint32_t h = next_++;
    while (h == 0u || h == 0xFFFF8000u || h == 0xFFFF8001u || objects_.count(h)) {
        h = next_++;
    }
    objects_.emplace(h, std::move(obj));
    return h;
}

std::shared_ptr<KObject> HandleTable::get(uint32_t handle) const {
    if (handle == kPseudoCurrentThread) {
        KThread* cur = Scheduler::get().current();
        return cur ? thread_object_for(cur) : nullptr;
    }
    if (handle == kPseudoCurrentProcess) return nullptr;

    std::lock_guard<std::mutex> g(mu_);
    auto it = objects_.find(handle);
    return it != objects_.end() ? it->second : nullptr;
}

bool HandleTable::close(uint32_t handle) {
    std::lock_guard<std::mutex> g(mu_);
    return objects_.erase(handle) != 0;
}

void HandleTable::clear() {
    std::lock_guard<std::mutex> g(mu_);
    objects_.clear();
    next_ = 1;
}

HandleTable& process_handle_table() {
    return g_table;
}

static void unregister_locked(WaitRecord* r) {
    for (KObject* o : r->objs) {
        if (o == nullptr) continue;
        auto& w = o->waiters;
        w.erase(std::remove(w.begin(), w.end(), r), w.end());
    }
    if (r->arb != nullptr) {
        auto& aw = r->arb->arb_waiters;
        aw.erase(std::remove(aw.begin(), aw.end(), r), aw.end());
    }
}

static void complete_locked(WaitRecord* r, uint32_t result, int32_t index, uint32_t reason) {
    if (r == nullptr || r->done) return;
    r->done = true;
    r->result = result;
    r->index = index;
    unregister_locked(r);
    Scheduler::get().wake_locked(r->thread, reason);
    if (g_woken_best != nullptr && r->thread->priority < *g_woken_best) {
        *g_woken_best = r->thread->priority;
    }
}

void signal_and_yield(const std::function<void()>& fn) {
    KThread* self = Scheduler::get().current();
    int32_t best = 0x7FFFFFFF;
    Scheduler::get().with_kernel_lock([&] {
        g_woken_best = &best;
        fn();
        g_woken_best = nullptr;
    });
    if (self != nullptr && best < self->priority) {
        Scheduler::get().yield();
    }
}

static bool try_satisfy_locked(WaitRecord* r) {
    if (r == nullptr || r->done) return false;
    if (r->arb != nullptr) return false;

    if (r->wait_all) {
        for (KObject* o : r->objs) {
            if (o == nullptr) continue;
            if (o->should_wait(r->thread)) return false;
        }
        for (KObject* o : r->objs) {
            if (o != nullptr) o->acquire(r->thread);
        }
        complete_locked(r, 0, -1, kWakeSignalledAll);
        return true;
    }

    for (size_t i = 0; i < r->objs.size(); ++i) {
        KObject* o = r->objs[i];
        if (o == nullptr) continue;
        if (!o->should_wait(r->thread)) {
            o->acquire(r->thread);
            complete_locked(r, 0, static_cast<int32_t>(i), static_cast<uint32_t>(i));
            return true;
        }
    }
    return false;
}

static bool by_priority_then_seq(const WaitRecord* a, const WaitRecord* b) {
    if (a->priority != b->priority) return a->priority < b->priority;
    return a->seq < b->seq;
}

void notify_locked(KObject* obj) {
    if (obj == nullptr) return;
    std::vector<WaitRecord*> waiters = obj->waiters;
    std::sort(waiters.begin(), waiters.end(), by_priority_then_seq);
    for (WaitRecord* rec : waiters) {
        if (rec != nullptr && !rec->done) {
            try_satisfy_locked(rec);
        }
    }
}

static void fire_due_locked(std::chrono::steady_clock::time_point now) {
    while (!g_timers.empty() && g_timers.begin()->first <= now) {
        TimerEntry e = g_timers.begin()->second;
        g_timers.erase(g_timers.begin());
        if (!e.is_timer) {
            auto it = g_current_wait.find(e.thread);
            if (it != g_current_wait.end() && it->second->gen == e.gen)
                complete_locked(it->second, kErrTimeout, -1, kWakeTimeout);
        } else {
            auto t = e.timer.lock();
            if (!t) continue;
            t->fire_locked();
            if (e.period_ns > 0)
                g_timers.emplace(now + std::chrono::nanoseconds(e.period_ns), e);
        }
    }
}

static void notify_timer_thread() {
    {
        std::lock_guard<std::mutex> lk(g_timer_cv_mu);
        ++g_timer_seq;
    }
    g_timer_cv.notify_all();
}

static void timer_main() {
    while (g_timer_running.load()) {
        uint64_t seen;
        {
            std::lock_guard<std::mutex> lk(g_timer_cv_mu);
            seen = g_timer_seq;
        }
        bool has_next = false;
        std::chrono::steady_clock::time_point next{};
        Scheduler::get().with_kernel_lock([&] {
            fire_due_locked(std::chrono::steady_clock::now());
            if (!g_timers.empty()) {
                has_next = true;
                next = g_timers.begin()->first;
            }
        });
        std::unique_lock<std::mutex> lk(g_timer_cv_mu);
        if (has_next)
            g_timer_cv.wait_until(lk, next, [&] { return g_timer_seq != seen || !g_timer_running.load(); });
        else
            g_timer_cv.wait(lk, [&] { return g_timer_seq != seen || !g_timer_running.load(); });
    }
}

static void ensure_timer_thread() {
    std::lock_guard<std::mutex> lk(g_timer_ctl);
    if (!g_timer_running.load()) {
        g_timer_running = true;
        g_timer_thread = std::thread(timer_main);
    }
}

static void cancel_wait_timer_locked(KThread* t, uint64_t gen) {
    for (auto it = g_timers.begin(); it != g_timers.end();) {
        const TimerEntry& e = it->second;
        if (!e.is_timer && e.thread == t && e.gen == gen)
            it = g_timers.erase(it);
        else
            ++it;
    }
}

void schedule_wait_timeout_locked(KThread* t, uint64_t gen, int64_t timeout_ns) {
    if (timeout_ns > 0) {
        g_timers.emplace(std::chrono::steady_clock::now() + std::chrono::nanoseconds(timeout_ns),
                         TimerEntry{false, t, std::weak_ptr<KTimer>(), gen, 0});
        notify_timer_thread();
    }
}

void timer_arm(std::shared_ptr<KTimer> timer, int64_t initial_ns, int64_t period_ns) {
    if (!timer) return;
    ensure_timer_thread();
    Scheduler::get().with_kernel_lock([timer, initial_ns, period_ns] {
        for (auto it = g_timers.begin(); it != g_timers.end();) {
            const TimerEntry& e = it->second;
            if (e.is_timer && e.timer.lock().get() == timer.get())
                it = g_timers.erase(it);
            else
                ++it;
        }
        timer->cancel();
        g_timers.emplace(std::chrono::steady_clock::now() + std::chrono::nanoseconds(initial_ns),
                         TimerEntry{true, nullptr, std::weak_ptr<KTimer>(timer), 0, period_ns});
    });
    notify_timer_thread();
}

void timer_cancel_locked(KTimer& timer) {
    for (auto it = g_timers.begin(); it != g_timers.end();) {
        const TimerEntry& e = it->second;
        if (e.is_timer && e.timer.lock().get() == &timer)
            it = g_timers.erase(it);
        else
            ++it;
    }
    timer.cancel();
}

static void stop_timer_thread() {
    std::lock_guard<std::mutex> lk(g_timer_ctl);
    if (g_timer_running.load()) {
        g_timer_running.store(false);
        notify_timer_thread();
        if (g_timer_thread.joinable()) g_timer_thread.join();
    }
}

void reset_objects_for_tests() {
    stop_timer_thread();  // joins the timer thread; no kernel lock held at that point
    Scheduler::get().with_kernel_lock([] {
        g_timers.clear();
        g_current_wait.clear();
        clear_thread_objects();
        g_table.clear();  // takes the table's own leaf lock, allowed under the kernel lock
    });
}

// At process exit the timer thread is detached, never joined: joining from a static destructor could deadlock against the kernel lock.
struct TimerThreadGuard {
    ~TimerThreadGuard() {
        if (g_timer_thread.joinable()) g_timer_thread.detach();
    }
};

static TimerThreadGuard g_timer_thread_guard;

// Wait on one or more kernel objects with optional timeout.
uint32_t wait_sync_n(const uint32_t* handles, int32_t n, bool wait_all, int64_t timeout_ns, int32_t* out_index) {
    KThread* self = Scheduler::get().current();
    if (self == nullptr) return kErrInvalidHandle;

    if (n < 0) return kErrOutOfRange;
    if (n == 0 || handles == nullptr) return kErrInvalidHandle;

    if (timeout_ns > 0) ensure_timer_thread();

    std::vector<std::shared_ptr<KObject>> holders;
    std::vector<KObject*> ptrs;
    WaitRecord rec{};
    uint32_t result = kErrInvalidHandle;
    int32_t out_idx = -1;
    bool must_block = false;

    holders.reserve(static_cast<size_t>(n));
    ptrs.reserve(static_cast<size_t>(n));

    Scheduler::get().with_kernel_lock([&]() {
        for (int32_t i = 0; i < n; ++i) {
            std::shared_ptr<KObject> obj = process_handle_table().get(handles[i]);
            if (!obj) { result = kErrInvalidHandle; return; }
            holders.push_back(std::move(obj));
            ptrs.push_back(holders.back().get());
        }

        bool ready = true;
        if (wait_all) {
            for (KObject* p : ptrs) {
                if (p->should_wait(self)) { ready = false; break; }
            }
            if (ready) {
                for (KObject* p : ptrs) p->acquire(self);
                result = 0;
                return;
            }
        } else {
            const int32_t cnt = static_cast<int32_t>(ptrs.size());
            ready = false;
            for (int32_t i = 0; i < cnt; ++i) {
                if (!ptrs[i]->should_wait(self)) {
                    ptrs[i]->acquire(self);
                    out_idx = i;
                    result = 0;
                    ready = true;
                    break;
                }
            }
            if (ready) return;
        }

        if (timeout_ns == 0) { result = kErrTimeout; return; }

        rec.thread = self;
        rec.gen = ++g_gen_counter;
        rec.seq = ++g_seq_counter;
        rec.priority = self->priority;
        rec.objs = ptrs;
        rec.wait_all = wait_all;
        rec.done = false;
        rec.result = 0;
        rec.index = -1;
        rec.arb = nullptr;
        rec.addr = 0;

        for (KObject* p : ptrs) p->waiters.push_back(&rec);
        g_current_wait[self] = &rec;
        schedule_wait_timeout_locked(self, rec.gen, timeout_ns);
        must_block = true;
    });

    if (must_block) Scheduler::get().block_current();

    Scheduler::get().with_kernel_lock([&]() {
        if (!must_block) return;
        if (!rec.done) {
            rec.done = true;
            rec.result = kErrTimeout;
            rec.index = -1;
            unregister_locked(&rec);
        }
        result = rec.result;
        out_idx = rec.index;
        g_current_wait.erase(self);
        cancel_wait_timer_locked(self, rec.gen);
    });

    if (out_index != nullptr && !wait_all && out_idx >= 0) *out_index = out_idx;
    return result;
}

uint32_t arbitrate(KAddressArbiter& arb, uint32_t addr, uint32_t type, int32_t value, int64_t timeout_ns) {
    KThread* self = Scheduler::get().current();
    if (self == nullptr) return kErrInvalidEnum;

    const bool timed = (type == kArbWaitIfLessThanTimeout ||
                        type == kArbDecrementAndWaitIfLessThanTimeout);
    if (timed && timeout_ns > 0) ensure_timer_thread();

    uint32_t result = 0;
    bool must_block = false;
    WaitRecord rec{};
    int32_t best = 0x7FFFFFFF;

    Scheduler::get().with_kernel_lock([&]() {
        if (type == kArbSignal) {
            const int32_t count = (value < 0) ? 0x7FFFFFFF : value;
            std::vector<WaitRecord*> cands;
            for (WaitRecord* w : arb.arb_waiters) {
                if (w == nullptr || w->done) continue;
                if (w->addr != addr) continue;
                cands.push_back(w);
            }
            std::sort(cands.begin(), cands.end(), by_priority_then_seq);
            for (size_t i = 0; i < cands.size() && static_cast<int32_t>(i) < count; ++i) {
                if (cands[i]->thread->priority < best) best = cands[i]->thread->priority;
                complete_locked(cands[i], 0, -1, 0);
            }
            result = 0;
            return;
        }

        if (type != kArbWaitIfLessThan && type != kArbDecrementAndWaitIfLessThan && !timed) {
            result = kErrInvalidEnum;
            return;
        }

        const int32_t cur = static_cast<int32_t>(MEM_READ32(addr));
        if (cur >= value) {
            result = 0;
            return;
        }

        if (type == kArbDecrementAndWaitIfLessThan || type == kArbDecrementAndWaitIfLessThanTimeout) {
            MEM_WRITE32(addr, static_cast<uint32_t>(cur - 1));
        }

        if (timed && timeout_ns == 0) {
            result = kErrTimeout;
            return;
        }

        rec.thread    = self;
        rec.gen       = ++g_gen_counter;
        rec.seq       = ++g_seq_counter;
        rec.priority  = self->priority;
        rec.objs.clear();
        rec.wait_all  = false;
        rec.done      = false;
        rec.result    = 0;
        rec.index     = -1;
        rec.arb       = &arb;
        rec.addr      = addr;

        arb.arb_waiters.push_back(&rec);
        g_current_wait[self] = &rec;

        if (timed) schedule_wait_timeout_locked(self, rec.gen, timeout_ns);

        must_block = true;
    });

    if (must_block) Scheduler::get().block_current();

    Scheduler::get().with_kernel_lock([&]() {
        if (must_block) {
            if (!rec.done) {
                rec.done   = true;
                rec.result = kErrTimeout;
                rec.index  = -1;
                unregister_locked(&rec);
            }
            result = rec.result;
            g_current_wait.erase(self);
            cancel_wait_timer_locked(self, rec.gen);
        }
    });

    if (type == kArbSignal && result == 0 && best < self->priority) {
        Scheduler::get().yield();
    }

    return result;
}

}  // namespace fab::kern
