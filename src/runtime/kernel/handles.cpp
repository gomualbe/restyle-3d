#include "runtime/kernel/handles.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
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

struct TimerEntry {
    bool is_timer = false;
    KThread* thread = nullptr;
    KTimer* timer = nullptr;
    uint64_t gen = 0;
    int64_t period_ns = 0;
};

std::multimap<std::chrono::steady_clock::time_point, TimerEntry> g_timers;
std::unordered_map<KTimer*, uint64_t> g_timer_gen;
std::thread g_timer_thread;
std::atomic<bool> g_timer_running{false};
std::mutex g_timer_ctl;
HandleTable g_table;

}  // namespace

uint32_t HandleTable::add(std::shared_ptr<KObject> obj) {
    uint32_t h = next_++;
    while (objects_.find(h) != objects_.end()) {
        h = ++next_;
    }
    objects_[h] = std::move(obj);
    return h;
}

std::shared_ptr<KObject> HandleTable::get(uint32_t handle) const {
    if (handle == kPseudoCurrentThread) {
        KThread* cur = Scheduler::get().current();
        return cur ? std::make_shared<KThreadObject>(cur) : nullptr;
    }
    if (handle == kPseudoCurrentProcess) {
        return nullptr;
    }
    auto it = objects_.find(handle);
    if (it == objects_.end()) {
        return nullptr;
    }
    return it->second;
}

bool HandleTable::close(uint32_t handle) {
    return objects_.erase(handle) > 0;
}

void HandleTable::clear() {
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

int32_t g_best_woken_prio = 0x7FFFFFFF;

static void complete_locked(WaitRecord* r, uint32_t result, int32_t index, uint32_t reason) {
    if (r == nullptr || r->done) return;
    r->done = true;
    r->result = result;
    r->index = index;
    unregister_locked(r);
    Scheduler::get().wake_locked(r->thread, reason);
    if (r->thread != nullptr && r->thread->priority < g_best_woken_prio) g_best_woken_prio = r->thread->priority;
}

void signal_and_yield(const std::function<void()>& fn) {
    KThread* self = Scheduler::get().current();
    if (self == nullptr) { Scheduler::get().with_kernel_lock([&] { fn(); }); return; }
    Scheduler::get().with_kernel_lock([&] { g_best_woken_prio = 0x7FFFFFFF; fn(); });
    int32_t best = 0x7FFFFFFF;
    Scheduler::get().with_kernel_lock([&] { best = g_best_woken_prio; g_best_woken_prio = 0x7FFFFFFF; });
    if (best < self->priority) Scheduler::get().yield();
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
            auto wit = g_current_wait.find(e.thread);
            if (wit != g_current_wait.end()) {
                WaitRecord* rec = wit->second;
                if (rec && rec->gen == e.gen) {
                    complete_locked(rec, kErrTimeout, -1, kWakeTimeout);
                }
            }
        } else {
            auto git = g_timer_gen.find(e.timer);
            const bool live = (git != g_timer_gen.end()) && (git->second == e.gen);
            if (live) {
                e.timer->fire_locked();
                if (e.period_ns > 0) {
                    g_timers.emplace(now + std::chrono::nanoseconds(e.period_ns), e);
                }
            }
        }
    }
}

static void timer_main() {
    while (g_timer_running.load()) {
        Scheduler::get().with_kernel_lock([] {
            fire_due_locked(std::chrono::steady_clock::now());
        });
        std::this_thread::sleep_for(std::chrono::microseconds(200));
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
        ensure_timer_thread();
        g_timers.emplace(
            std::chrono::steady_clock::now() + std::chrono::nanoseconds(timeout_ns),
            TimerEntry{false, t, nullptr, gen, 0});
    }
}

void timer_arm(KTimer& timer, int64_t initial_ns, int64_t period_ns) {
    ensure_timer_thread();
    Scheduler::get().with_kernel_lock([&timer, initial_ns, period_ns] {
        uint64_t gen = ++g_gen_counter;
        g_timer_gen[&timer] = gen;
        timer.cancel();
        g_timers.emplace(
            std::chrono::steady_clock::now() + std::chrono::nanoseconds(initial_ns),
            TimerEntry{true, nullptr, &timer, gen, period_ns});
    });
}

void timer_cancel_locked(KTimer& timer) {
    g_timer_gen[&timer] = ++g_gen_counter;
    timer.cancel();
}

static void stop_timer_thread() {
    std::lock_guard<std::mutex> lk(g_timer_ctl);
    if (g_timer_running.load()) {
        g_timer_running.store(false);
        if (g_timer_thread.joinable()) {
            g_timer_thread.join();
        }
    }
}

void reset_objects_for_tests() {
    stop_timer_thread();
    Scheduler::get().with_kernel_lock([] {
        g_timers.clear();
        g_timer_gen.clear();
        g_current_wait.clear();
        g_table.clear();
    });
}

struct TimerThreadGuard {
    ~TimerThreadGuard() { stop_timer_thread(); }
};

static TimerThreadGuard g_timer_thread_guard;

uint32_t wait_sync_n(const uint32_t* handles, int32_t n, bool wait_all, int64_t timeout_ns, int32_t* out_index) {
    KThread* self = Scheduler::get().current();
    if (self == nullptr) return kErrInvalidHandle;
    if (n <= 0 || handles == nullptr) return kErrInvalidHandle;

    std::vector<std::shared_ptr<KObject>> holders;
    std::vector<KObject*> ptrs;
    WaitRecord rec{};
    uint32_t result = kErrInvalidHandle;
    int32_t out_idx = -1;
    bool must_block = false;

    Scheduler::get().with_kernel_lock([&]() {
        bool invalid = false;
        for (int32_t i = 0; i < n; ++i) {
            auto o = process_handle_table().get(handles[i]);
            if (!o) { invalid = true; break; }
            holders.push_back(o);
            ptrs.push_back(o.get());
        }
        if (invalid) { result = kErrInvalidHandle; return; }

        bool ready = false;
        if (wait_all) {
            ready = true;
            for (KObject* p : ptrs) {
                if (p->should_wait(self)) { ready = false; break; }
            }
            if (ready) {
                for (KObject* p : ptrs) p->acquire(self);
                result = 0u;
                out_idx = -1;
            }
        } else {
            for (int32_t i = 0; i < static_cast<int32_t>(ptrs.size()); ++i) {
                if (!ptrs[i]->should_wait(self)) {
                    ptrs[i]->acquire(self);
                    ready = true;
                    out_idx = i;
                    result = 0u;
                    break;
                }
            }
        }
        if (ready) return;

        if (timeout_ns == 0) { result = kErrTimeout; return; }

        rec.thread = self;
        rec.gen = ++g_gen_counter;
        rec.seq = ++g_seq_counter;
        rec.priority = self->priority;
        rec.objs = ptrs;
        rec.wait_all = wait_all;
        rec.done = false;
        rec.result = 0u;
        rec.index = -1;
        rec.arb = nullptr;
        rec.addr = 0;

        for (KObject* p : ptrs) p->waiters.push_back(&rec);
        g_current_wait[self] = &rec;
        schedule_wait_timeout_locked(self, rec.gen, timeout_ns);
        must_block = true;
    });

    if (must_block) {
        Scheduler::get().block_current();
    }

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

    uint32_t result = 0;
    bool must_block = false;
    WaitRecord rec{};

    Scheduler::get().with_kernel_lock([&]() {
        if (type == kArbSignal) {
            const int64_t count = (value < 0) ? static_cast<int64_t>(0x7FFFFFFF)
                                              : static_cast<int64_t>(value);
            std::vector<WaitRecord*> cands;
            for (WaitRecord* r : arb.arb_waiters) {
                if (r != nullptr && r->addr == addr && !r->done) cands.push_back(r);
            }
            std::sort(cands.begin(), cands.end(), by_priority_then_seq);
            for (size_t i = 0; i < cands.size() && static_cast<int64_t>(i) < count; ++i) {
                complete_locked(cands[i], 0, -1, 0);
            }
            result = 0;
            return;
        }

        if (type == kArbWaitIfLessThan || type == kArbDecrementAndWaitIfLessThan ||
            type == kArbWaitIfLessThanTimeout || type == kArbDecrementAndWaitIfLessThanTimeout) {
            const int32_t cur = static_cast<int32_t>(MEM_READ32(addr));
            if (cur >= value) {
                result = 0;
                return;
            }

            if (type == kArbDecrementAndWaitIfLessThan || type == kArbDecrementAndWaitIfLessThanTimeout) {
                MEM_WRITE32(addr, static_cast<uint32_t>(cur - 1));
            }

            const bool timed = (type == kArbWaitIfLessThanTimeout ||
                                type == kArbDecrementAndWaitIfLessThanTimeout);
            if (timed && timeout_ns == 0) {
                result = kErrTimeout;
                return;
            }

            rec.thread = self;
            rec.gen = ++g_gen_counter;
            rec.seq = ++g_seq_counter;
            rec.priority = self->priority;
            rec.objs.clear();
            rec.wait_all = false;
            rec.done = false;
            rec.result = 0;
            rec.index = -1;
            rec.arb = &arb;
            rec.addr = addr;

            arb.arb_waiters.push_back(&rec);
            g_current_wait[self] = &rec;

            if (timed) schedule_wait_timeout_locked(self, rec.gen, timeout_ns);

            must_block = true;
            return;
        }

        result = kErrInvalidEnum;
    });

    if (must_block) {
        Scheduler::get().block_current();
    }

    Scheduler::get().with_kernel_lock([&]() {
        if (!must_block) return;
        if (!rec.done) {
            rec.done = true;
            rec.result = kErrTimeout;
            rec.index = -1;
            unregister_locked(&rec);
        }
        result = rec.result;
        g_current_wait.erase(self);
        cancel_wait_timer_locked(self, rec.gen);
    });

    return result;
}

}  // namespace fab::kern
