#include "doctest/doctest.h"
#include "runtime/kernel/handles.hpp"
#include "runtime/kernel/scheduler.hpp"
#include "fabstyle/mem.h"
#include "runtime/memory.hpp"
#include <atomic>
#include <vector>
#include "fabstyle/cpu_context.h"

#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <thread>

namespace {

bool finishes_within(std::function<void()> scenario, std::chrono::milliseconds limit) {
    auto done = std::make_shared<std::promise<void>>();
    std::future<void> ready = done->get_future();
    std::thread([scenario, done] {
        scenario();
        done->set_value();
    }).detach();
    return ready.wait_for(limit) == std::future_status::ready;
}

bool run_guest(std::function<void(fab::kern::KThread*)> body, std::chrono::milliseconds limit) {
    fab::kern::Scheduler::get().reset_for_tests();
    fab::kern::reset_objects_for_tests();
    return finishes_within([body] {
        auto drv = std::make_shared<fab::kern::KThread>();
        drv->id = 0;
        drv->priority = 0x3F;
        drv->processor = 0;
        drv->ctx = CPUContext{};
        drv->mxcsr = 0x1F80;
        fab::kern::Scheduler::get().adopt_current(drv.get());
        body(drv.get());
        fab::kern::Scheduler::get().exit_current();
    }, limit);
}

}  // namespace

TEST_CASE("event oneshot auto clears") {
    bool ok = run_guest([&](fab::kern::KThread*) {
        auto ev = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::OneShot);
        uint32_t h = fab::kern::process_handle_table().add(ev);
        fab::kern::Scheduler::get().with_kernel_lock([&] { ev->set(); });
        uint32_t hs[1] = {h};
        int32_t idx = -1;
        CHECK(fab::kern::wait_sync_n(hs, 1, false, 0, &idx) == 0u);
        CHECK(idx == 0);
        CHECK(fab::kern::wait_sync_n(hs, 1, false, 0, &idx) == fab::kern::kErrTimeout);
    }, std::chrono::milliseconds(5000));
    CHECK(ok);
}

TEST_CASE("event sticky stays signalled") {
    bool ok = run_guest([&](fab::kern::KThread*) {
        auto ev = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::Sticky);
        uint32_t h = fab::kern::process_handle_table().add(ev);
        fab::kern::Scheduler::get().with_kernel_lock([&] { ev->set(); });
        uint32_t hs[1] = {h};
        int32_t idx = -1;
        CHECK(fab::kern::wait_sync_n(hs, 1, false, 0, &idx) == 0u);
        CHECK(fab::kern::wait_sync_n(hs, 1, false, 0, &idx) == 0u);
        fab::kern::Scheduler::get().with_kernel_lock([&] { ev->clear(); });
        CHECK(fab::kern::wait_sync_n(hs, 1, false, 0, &idx) == fab::kern::kErrTimeout);
    }, std::chrono::milliseconds(5000));
    CHECK(ok);
}

TEST_CASE("event pulse with no waiters stays clear") {
    bool ok = run_guest([&](fab::kern::KThread*) {
        auto ev = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::Pulse);
        uint32_t h = fab::kern::process_handle_table().add(ev);
        fab::kern::Scheduler::get().with_kernel_lock([&] { ev->set(); });
        uint32_t hs[1] = {h};
        int32_t idx = -1;
        CHECK(fab::kern::wait_sync_n(hs, 1, false, 0, &idx) == fab::kern::kErrTimeout);
    }, std::chrono::milliseconds(5000));
    CHECK(ok);
}

TEST_CASE("mutex recursive lock and owner-only release") {
    bool ok = run_guest([](fab::kern::KThread* self) {
        auto m = std::make_shared<fab::kern::KMutex>();
        uint32_t h = fab::kern::process_handle_table().add(m);
        uint32_t hs[1] = {h}; int32_t idx = -1;
        CHECK(fab::kern::wait_sync_n(hs, 1, false, 0, &idx) == 0u);
        CHECK(fab::kern::wait_sync_n(hs, 1, false, 0, &idx) == 0u);
        uint32_t err = 0;
        fab::kern::Scheduler::get().with_kernel_lock([&] { err = m->release(self); });
        CHECK(err == 0u);
        fab::kern::Scheduler::get().with_kernel_lock([&] { err = m->release(self); });
        CHECK(err == 0u);
        fab::kern::Scheduler::get().with_kernel_lock([&] { err = m->release(self); });
        CHECK(err == fab::kern::kErrNotOwner);
    }, std::chrono::milliseconds(5000));
    CHECK(ok);
}

TEST_CASE("mutex release by non-owner fails") {
    bool ok = run_guest([](fab::kern::KThread* self) {
        auto m = std::make_shared<fab::kern::KMutex>();
        uint32_t h = fab::kern::process_handle_table().add(m);
        uint32_t hs[1] = {h}; int32_t idx = -1;
        CHECK(fab::kern::wait_sync_n(hs, 1, false, 0, &idx) == 0u);
        fab::kern::KThread other{}; other.id = 99; other.priority = 0x20;
        uint32_t err = 0;
        fab::kern::Scheduler::get().with_kernel_lock([&] { err = m->release(&other); });
        CHECK(err == fab::kern::kErrNotOwner);
        fab::kern::Scheduler::get().with_kernel_lock([&] { err = m->release(self); });
        CHECK(err == 0u);
    }, std::chrono::milliseconds(5000));
    CHECK(ok);
}

TEST_CASE("semaphore count and max") {
    bool ok = run_guest([](fab::kern::KThread* self) {
        (void)self;
        auto s = std::make_shared<fab::kern::KSemaphore>(1, 2);
        uint32_t h = fab::kern::process_handle_table().add(s);
        uint32_t hs[1] = {h}; int32_t idx = -1;
        CHECK(fab::kern::wait_sync_n(hs, 1, false, 0, &idx) == 0u);
        CHECK(fab::kern::wait_sync_n(hs, 1, false, 0, &idx) == fab::kern::kErrTimeout);
        uint32_t err = 0; int32_t prev = -1;
        fab::kern::Scheduler::get().with_kernel_lock([&] { err = s->release(1u, &prev); });
        CHECK(err == 0u); CHECK(prev == 0);
        fab::kern::Scheduler::get().with_kernel_lock([&] { err = s->release(2u, &prev); });
        CHECK(err == fab::kern::kErrOutOfRange);
        CHECK(fab::kern::wait_sync_n(hs, 1, false, 0, &idx) == 0u);
    }, std::chrono::milliseconds(5000));
    CHECK(ok);
}

TEST_CASE("wait all needs every handle") {
    bool ok = run_guest([&](fab::kern::KThread* self) {
        (void)self;
        auto a = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::Sticky);
        auto b = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::Sticky);
        uint32_t ha = fab::kern::process_handle_table().add(a);
        uint32_t hb = fab::kern::process_handle_table().add(b);
        fab::kern::Scheduler::get().with_kernel_lock([&] { a->set(); });
        uint32_t hs[2] = {ha, hb};
        int32_t idx = -1;
        CHECK(fab::kern::wait_sync_n(hs, 2, true, 0u, &idx) == fab::kern::kErrTimeout);
        fab::kern::Scheduler::get().with_kernel_lock([&] { b->set(); });
        idx = -1;
        CHECK(fab::kern::wait_sync_n(hs, 2, true, 0u, &idx) == 0u);
    }, std::chrono::milliseconds(5000));
    CHECK(ok);
}

TEST_CASE("wait any returns lowest signalled index") {
    bool ok = run_guest([&](fab::kern::KThread* self) {
        (void)self;
        auto a = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::Sticky);
        auto b = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::Sticky);
        uint32_t hs[2] = {fab::kern::process_handle_table().add(a),
                          fab::kern::process_handle_table().add(b)};
        fab::kern::Scheduler::get().with_kernel_lock([&] { b->set(); });
        int32_t idx = -1;
        CHECK(fab::kern::wait_sync_n(hs, 2, false, 0u, &idx) == 0u);
        CHECK(idx == 1);
        fab::kern::Scheduler::get().with_kernel_lock([&] { a->set(); });
        idx = -1;
        CHECK(fab::kern::wait_sync_n(hs, 2, false, 0u, &idx) == 0u);
        CHECK(idx == 0);
    }, std::chrono::milliseconds(5000));
    CHECK(ok);
}

TEST_CASE("invalid handle is reported") {
    bool ok = run_guest([&](fab::kern::KThread* self) {
        (void)self;
        uint32_t hs[1] = {0xDEADBEEFu};
        int32_t idx = -1;
        CHECK(fab::kern::wait_sync_n(hs, 1, false, 0u, &idx) == fab::kern::kErrInvalidHandle);
    }, std::chrono::milliseconds(5000));
    CHECK(ok);
}

TEST_CASE("poll with no signalled handle times out at once") {
    bool ok = run_guest([&](fab::kern::KThread* self) {
        (void)self;
        auto a = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::Sticky);
        uint32_t hs[1] = {fab::kern::process_handle_table().add(a)};
        int32_t idx = -1;
        CHECK(fab::kern::wait_sync_n(hs, 1, false, 0u, &idx) == fab::kern::kErrTimeout);
    }, std::chrono::milliseconds(5000));
    CHECK(ok);
}

TEST_CASE("timeout vs signal race") {
    bool ok = run_guest([&](fab::kern::KThread* self) {
        (void)self;
        int signalled = 0, timed_out = 0, other = 0;
        for (int i = 0; i < 1000; ++i) {
            auto e = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::Sticky);
            uint32_t h = fab::kern::process_handle_table().add(e);
            uint32_t hs[1] = {h};
            int32_t idx = -1;
            auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1);
            std::thread t([e, deadline] {
                std::this_thread::sleep_until(deadline);
                fab::kern::Scheduler::get().with_kernel_lock([&] { e->set(); });
            });
            int64_t timeout_ns = 1000000;
            uint32_t r = fab::kern::wait_sync_n(hs, 1, false, timeout_ns, &idx);
            t.join();
            CHECK_FALSE(fab::kern::Scheduler::get().has_pending_wake_for_tests());
            if (r == 0u && idx == 0) { ++signalled; }
            else if (r == fab::kern::kErrTimeout) { ++timed_out; }
            else { ++other; }
            fab::kern::Scheduler::get().with_kernel_lock([&] { e->clear(); });
        }
        CHECK(other == 0);
        CHECK(signalled + timed_out == 1000);
    }, std::chrono::milliseconds(20000));
    CHECK(ok);
}

TEST_CASE("satisfied wait leaves no stale timeout") {
    bool ok = run_guest([&](fab::kern::KThread* self) {
        (void)self;
        auto a = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::Sticky);
        auto b = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::Sticky);
        uint32_t ha = fab::kern::process_handle_table().add(a);
        uint32_t hb = fab::kern::process_handle_table().add(b);
        std::thread t([a] {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            fab::kern::Scheduler::get().with_kernel_lock([&] { a->set(); });
        });
        uint32_t hs_a[1] = {ha};
        int32_t idx_a = -1;
        CHECK(fab::kern::wait_sync_n(hs_a, 1, false, (int64_t)20000000, &idx_a) == 0u);
        uint32_t hs_b[1] = {hb};
        int32_t idx_b = -1;
        auto start = std::chrono::steady_clock::now();
        uint32_t r = fab::kern::wait_sync_n(hs_b, 1, false, (int64_t)200000000, &idx_b);
        int64_t elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
        CHECK(r == fab::kern::kErrTimeout);
        CHECK(elapsed_ms >= 150);
        t.join();
    }, std::chrono::milliseconds(20000));
    CHECK(ok);
}
TEST_CASE("arbiter signal wakes the highest priority waiter first") {
    static bool mem_ok = fab::mem_init();
    REQUIRE(mem_ok);
    MEM_WRITE32(0x08000100u, 0u);

    auto blocked = std::make_shared<std::atomic<int>>(0);
    auto done = std::make_shared<std::atomic<int>>(0);
    auto log = std::make_shared<std::vector<int>>();

    bool ok = run_guest([blocked, done, log](fab::kern::KThread*) {
        auto arb = std::make_shared<fab::kern::KAddressArbiter>();
        fab::kern::process_handle_table().add(arb);

        auto make_waiter = [arb, blocked, done, log](int id) {
            return [arb, blocked, done, log, id](fab::kern::KThread*) {
                blocked->fetch_add(1);
                uint32_t r = fab::kern::arbitrate(*arb, 0x08000100u,
                                                  fab::kern::kArbWaitIfLessThan, 1, -1);
                CHECK(r == 0u);
                log->push_back(id);
                done->fetch_add(1);
            };
        };

        fab::kern::Scheduler::get().spawn(0x30, 0, make_waiter(1));
        fab::kern::Scheduler::get().spawn(0x20, 0, make_waiter(2));
        fab::kern::Scheduler::get().spawn(0x20, 0, make_waiter(3));

        while (blocked->load() < 3) fab::kern::Scheduler::get().yield();

        fab::kern::arbitrate(*arb, 0x08000100u, fab::kern::kArbSignal, 1, 0);
        CHECK(log->size() == 1);
        CHECK((*log)[0] == 2);

        fab::kern::arbitrate(*arb, 0x08000100u, fab::kern::kArbSignal, -1, 0);
        while (done->load() < 3) fab::kern::Scheduler::get().yield();

        CHECK(log->size() == 3);
        CHECK((*log)[1] == 3);
        CHECK((*log)[2] == 1);
    }, std::chrono::milliseconds(10000));

    CHECK(ok);
}

TEST_CASE("one-shot timer fires once and wakes a waiter") {
    bool ok = run_guest([](fab::kern::KThread*) {
        auto t = std::make_shared<fab::kern::KTimer>(fab::kern::ResetType::OneShot);
        uint32_t h = fab::kern::process_handle_table().add(t);
        fab::kern::timer_arm(t, 5000000LL, 0);

        uint32_t hs[1] = {h};
        int32_t idx = -1;
        uint32_t r = fab::kern::wait_sync_n(hs, 1, false, 1000000000LL, &idx);
        CHECK(r == 0u);

        idx = -1;
        r = fab::kern::wait_sync_n(hs, 1, false, 0, &idx);
        CHECK(r == fab::kern::kErrTimeout);

        fab::kern::process_handle_table().close(h);
    }, std::chrono::milliseconds(10000));
    CHECK(ok);
}

TEST_CASE("periodic timer fires repeatedly") {
    bool ok = run_guest([](fab::kern::KThread*) {
        auto t = std::make_shared<fab::kern::KTimer>(fab::kern::ResetType::OneShot);
        uint32_t h = fab::kern::process_handle_table().add(t);
        fab::kern::timer_arm(t, 1000000LL, 1000000LL);

        uint32_t hs[1] = {h};
        for (int i = 0; i < 5; ++i) {
            int32_t idx = -1;
            uint32_t r = fab::kern::wait_sync_n(hs, 1, false, 1000000000LL, &idx);
            CHECK(r == 0u);
        }

        fab::kern::process_handle_table().close(h);
    }, std::chrono::milliseconds(10000));
    CHECK(ok);
}

TEST_CASE("destroyed armed timer does not crash or wake anyone") {
    bool ok = run_guest([](fab::kern::KThread*) {
        auto t = std::make_shared<fab::kern::KTimer>(fab::kern::ResetType::OneShot);
        uint32_t h = fab::kern::process_handle_table().add(t);
        fab::kern::timer_arm(t, 2000000LL, 0);

        fab::kern::process_handle_table().close(h);
        t.reset();

        auto e = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::Sticky);
        uint32_t he = fab::kern::process_handle_table().add(e);
        uint32_t hs[1] = {he};
        int32_t idx = -1;
        uint32_t r = fab::kern::wait_sync_n(hs, 1, false, 20000000LL, &idx);
        CHECK(r == fab::kern::kErrTimeout);

        fab::kern::process_handle_table().close(he);
    }, std::chrono::milliseconds(10000));
    CHECK(ok);
}


TEST_CASE("arbiter timed wait expires") {
    static bool mem_ok = fab::mem_init();
    REQUIRE(mem_ok);
    MEM_WRITE32(0x08000200u, 0u);
    auto arb = std::make_shared<fab::kern::KAddressArbiter>();
    fab::kern::process_handle_table().add(arb);
    bool ok = run_guest([&](fab::kern::KThread*) {
        uint32_t r = fab::kern::arbitrate(*arb, 0x08000200u, fab::kern::kArbWaitIfLessThanTimeout, 1, 1000000);
        CHECK(r == fab::kern::kErrTimeout);
        MEM_WRITE32(0x08000200u, 5u);
        uint32_t r2 = fab::kern::arbitrate(*arb, 0x08000200u, fab::kern::kArbWaitIfLessThanTimeout, 1, 1000000);
        CHECK(r2 == 0u);
    }, std::chrono::milliseconds(10000));
    CHECK(ok);
}

TEST_CASE("signal_and_yield lets a higher priority waiter run first") {
    bool ok = run_guest([](fab::kern::KThread*) {
        auto ev = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::Sticky);
        uint32_t h = fab::kern::process_handle_table().add(ev);
        auto ran = std::make_shared<std::atomic<int>>(0);
        auto waiting = std::make_shared<std::atomic<int>>(0);

        fab::kern::Scheduler::get().spawn(0x20, 0, [ev, h, ran, waiting](fab::kern::KThread*) {
            waiting->fetch_add(1);
            uint32_t hs[1] = {h};
            int32_t idx = -1;
            fab::kern::wait_sync_n(hs, 1, false, -1, &idx);
            ran->fetch_add(1);
        });

        while (waiting->load() < 1) {
            fab::kern::Scheduler::get().yield();
        }

        fab::kern::signal_and_yield([ev] { ev->set(); });

        CHECK(ran->load() == 1);
    }, std::chrono::milliseconds(5000));
    CHECK(ok);
}

TEST_CASE("wait with a negative handle count is out of range") {
    bool ok = run_guest([](fab::kern::KThread*) {
        uint32_t hs[1] = {0u};
        int32_t idx = -1;
        CHECK(fab::kern::wait_sync_n(hs, -1, false, 0, &idx) == fab::kern::kErrOutOfRange);
        CHECK(idx == -1);
        CHECK(fab::kern::wait_sync_n(hs, 0, false, 0, &idx) == fab::kern::kErrInvalidHandle);
    }, std::chrono::milliseconds(5000));
    CHECK(ok);
}
