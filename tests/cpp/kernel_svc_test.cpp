#include "doctest/doctest.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <csetjmp>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "fabstyle/cpu_context.h"
#include "fabstyle/dispatch.h"
#include "fabstyle/guest_control.h"
#include "fabstyle/mem.h"
#include "runtime/kernel/svc.hpp"
#include "runtime/kernel/memory_mgr.hpp"
#include "runtime/kernel/handles.hpp"
#include "runtime/kernel/scheduler.hpp"
#include "runtime/memory.hpp"

// Test-only function table: the kernel links the dispatcher, which needs the generated table.
const FuncEntry g_func_table[] = {{0u, nullptr}};
const size_t g_func_count = 0;

namespace {
using namespace fab::kern;
struct StopRecord { bool stopped = false; int kind = -1; int exit_code = -1; std::string msg; }; static StopRecord g_stop;
static void record_stop(int kind, int code, const char* msg, void*) { g_stop = StopRecord{true, kind, code, msg ? msg : ""}; }

template <class F> StopRecord run_guarded(F fn) { g_stop = StopRecord{}; std::jmp_buf jb;
  if (setjmp(jb) == 0) { fab_stop_arm(&jb, record_stop, nullptr); fn(); fab_stop_disarm(); } else { fab_stop_disarm(); g_stop.stopped = true; }
  return g_stop; }

void setup_guest() { fab::mem_init();
  if (!fab::mem_is_mapped(0x0FFE0000u)) fab::mem_map(0x0FFE0000u, 0x1000u, true);
  if (!fab::mem_is_mapped(0x1FF82000u)) fab::mem_map(0x1FF82000u, 0x1000u, false);
  reset_objects_for_tests(); reset_memory_for_tests(); reset_svc_for_tests(); set_log_sink(nullptr); }

void svc(CPUContext& c, uint32_t imm) { svc_dispatch(&c, imm, 0x00104B30u); }

bool run_as_driver(std::function<void()> body, std::chrono::milliseconds limit = std::chrono::milliseconds(2000)) {
  Scheduler::get().reset_for_tests(); auto pr = std::make_shared<std::promise<void>>(); std::future<void> fut = pr->get_future();
  std::thread([pr, body] { auto d = std::make_shared<KThread>(); d->id = 0; d->priority = 0x3F; d->processor = 0; d->mxcsr = 0x1F80u;
    Scheduler::get().adopt_current(d.get()); body(); Scheduler::get().exit_current(); pr->set_value(); }).detach();
  return fut.wait_for(limit) == std::future_status::ready; }
}  // namespace
TEST_CASE("unknown svc stops with exit 4 and exact message") {
    setup_guest();
    CPUContext c{};
    StopRecord st = run_guarded([&] {
        svc_dispatch(&c, 0x7F, 0x00104B30u);
    });
    CHECK(st.stopped);
    CHECK(st.kind == 1);
    CHECK(st.exit_code == 4);
    CHECK(st.msg == "UNIMPL SVC 0x7F at 0x00104B30");
}

TEST_CASE("break logs reason and stops with exit 4") {
    setup_guest();

    CPUContext c{};
    c.r[0] = 2;

    StopRecord st = run_guarded([&] {
        svc_dispatch(&c, 0x3C, 0x00104B30u);
    });

    CHECK(st.stopped);
    CHECK(st.exit_code == 4);
    CHECK(st.msg == "GUEST BREAK reason=2");

    set_log_sink(nullptr);
}

TEST_CASE("output debug string reaches the log sink") {
    setup_guest();

    std::vector<std::string> lines;
    set_log_sink([&lines](const std::string& s) { lines.push_back(s); });

    const char* txt = "hello";
    for (uint32_t i = 0; i < 5; ++i) MEM_WRITE8(0x0FFE0200u + i, txt[i]);

    CPUContext c{};
    c.r[0] = 0x0FFE0200u;
    c.r[1] = 5;
    svc(c, 0x3D);

    bool found = false;
    for (auto& s : lines) if (s.find("hello") != std::string::npos) found = true;
    CHECK(found);

    set_log_sink(nullptr);
}

TEST_CASE("exit process halts with exit 0") {
    setup_guest();
    CPUContext c{};
    StopRecord st = run_guarded([&] { svc_dispatch(&c, 0x03, 0x00104B30u); });
    CHECK(st.stopped);
    CHECK(st.kind == 0);
    CHECK(st.exit_code == 0);
    CHECK(st.msg == "ExitProcess");
}

TEST_CASE("sleep thread with timeout waits at least the requested time") {
    setup_guest();
    CHECK(run_as_driver([]{
        auto t0 = std::chrono::steady_clock::now();
        CPUContext c{};
        c.r[0] = 20000000u; // 20 ms, low word of ns timeout
        c.r[1] = 0;         // high word
        svc(c, 0x0A);       // SleepThread
        CHECK(c.r[0] == 0);
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now() - t0).count();
        CHECK(ms >= 15);
    }));
}

static uint32_t fake_connect(const std::string& name, uint32_t* out_handle) {
    if (name == "srv:") {
        *out_handle = 0x2A;
        return 0;
    }
    return 0xD8E007F7u;
}

TEST_CASE("system memory init maps config and shared pages") {
    setup_guest();

    SysConfig cfg{};
    init_system_memory(cfg);

    CHECK(fab::mem_is_mapped(0x1FF80000u));
    CHECK(fab::mem_is_mapped(0x1FF81000u));
}

TEST_CASE("trace flag logs each svc to the log sink") {
    setup_guest();
    std::vector<std::string> lines;
    set_log_sink([&lines](const std::string& s) { lines.push_back(s); });
    g_trace_svc = true;
    CPUContext c{};
    svc(c, 0x28);
    g_trace_svc = false;
    set_log_sink(nullptr);
    bool found = false;
    for (auto& s : lines) if (s.find("SVC 0x28") != std::string::npos) found = true;
    CHECK(found);
}

TEST_CASE("get system tick is monotonic and near 268111856 Hz") {
    setup_guest();
    auto read_tick = [] {
        CPUContext c{};
        svc(c, 0x28);
        return (uint64_t(c.r[1]) << 32) | uint64_t(c.r[0]);
    };
    const auto t0 = std::chrono::steady_clock::now();
    const uint64_t a = read_tick();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    const uint64_t b = read_tick();
    const auto t1 = std::chrono::steady_clock::now();
    CHECK(b >= a);
    const double elapsed = std::chrono::duration<double>(t1 - t0).count();
    const double expected = 268111856.0 * elapsed;
    const double got = double(b - a);
    INFO("tick delta = " << (b - a) << ", elapsed = " << elapsed
                         << " s, expected ~= " << expected);
    CHECK(got > expected * 0.95);
    CHECK(got < expected * 1.05);
}


TEST_CASE("control_memory commits heap and query reports it") {
    setup_guest();
    CPUContext c{};
    c.r[0] = 3;              // op: COMMIT
    c.r[1] = 0x08000000u;    // addr0
    c.r[2] = 0;              // addr1
    c.r[3] = 0x2000u;        // size
    c.r[4] = 3;              // permission
    svc(c, 0x01);            // ControlMemory

    CHECK(c.r[0] == 0);
    CHECK(c.r[1] == 0x08000000u);

    MemRegion mr{};
    CHECK(query_memory(0x08000000u, &mr) == 0);
    CHECK(mr.base == 0x08000000u);
    CHECK(mr.size >= 0x2000u);
    CHECK(mr.state != 0);
}

TEST_CASE("linear commit returns linear address and va_to_pa maps it") {
    setup_guest();
    CPUContext c{};
    c.r[0] = 0x10003u; // ControlMemory: COMMIT in LINEAR region
    c.r[1] = 0u;       // addr0: kernel picks
    c.r[2] = 0u;       // addr1
    c.r[3] = 0x3000u;  // size
    c.r[4] = 3u;       // permissions
    svc(c, 0x01);

    CHECK(c.r[0] == 0);
    const uint32_t va = c.r[1];
    CHECK(va >= kLinearBase);
    CHECK(va < kLinearBase + kLinearSize);

    const uint32_t pa = va_to_pa(va);
    CHECK(pa == va - kLinearBase + kLinearPhysBase);
    CHECK(pa_to_va(pa) == va);
    CHECK(va_to_pa(0x00100000u) == 0);
}

TEST_CASE("event created with nonzero out slot and wait returns index zero") {
    setup_guest();
    bool ok = run_as_driver([]{
        CPUContext c{};
        c.r[0] = 0x0FFE0100u; // unused out-pointer slot, deliberately nonzero
        c.r[1] = 0;           // reset type: OneShot
        svc(c, 0x17);         // CreateEvent
        CHECK(c.r[0] == 0);
        const uint32_t h = c.r[1];

        CPUContext s{};
        s.r[0] = h;
        svc(s, 0x18);         // SignalEvent
        CHECK(s.r[0] == 0);

        MEM_WRITE32(0x0FFE0100u, h);

        CPUContext w{};
        w.r[0] = 0;           // timeout low
        w.r[1] = 0x0FFE0100u; // handles array pointer
        w.r[2] = 1;           // count
        w.r[3] = 0;           // wait_all
        w.r[4] = 0;           // timeout high
        svc(w, 0x25);         // WaitSynchronizationN
        CHECK(w.r[0] == 0);
        CHECK(w.r[1] == 0);   // index of the signaled handle
    });
    CHECK(ok);
}

TEST_CASE("wait with zero timeout on unsignalled event reports timeout code") {
    setup_guest();
    CHECK(run_as_driver([]{
        CPUContext c{};
        c.r[1] = 0;                 // reset type: none
        svc(c, 0x17);               // CreateEvent
        CHECK(c.r[0] == 0);         // handle in r1
        MEM_WRITE32(0x0FFE0100u, c.r[1]);

        CPUContext w{};
        w.r[0] = 0;                 // timeout low  -> poll
        w.r[1] = 0x0FFE0100u;       // handles array pointer
        w.r[2] = 1;                 // count
        w.r[3] = 0;                 // wait_all
        w.r[4] = 0;                 // timeout high
        svc(w, 0x25);               // WaitSynchronizationN
        CHECK(w.r[0] == 0x09401BFEu);
    }));
}

TEST_CASE("query memory through svc returns registers r1 to r5 with heap and linear states") {
    setup_guest();

    CPUContext c{};
    c.r[0] = 3u;              // ControlMemory: COMMIT
    c.r[1] = 0x08000000u;     // addr0
    c.r[2] = 0x08000000u;     // addr1
    c.r[3] = 0x2000u;         // size
    c.r[4] = 3u;              // permission RW
    svc(c, 0x01);

    CPUContext q{};
    q.r[2] = 0x08000000u;     // QueryMemory address
    svc(q, 0x02);
    CHECK(q.r[0] == 0);       // result: success
    CHECK(q.r[1] == 0x08000000u);
    CHECK(q.r[2] >= 0x2000u);
    CHECK(q.r[3] == 3u);      // permission RW
    CHECK(q.r[4] == 5u);      // state: PRIVATE (heap)
    CHECK(q.r[5] == 0u);      // page flags

    c = CPUContext{};
    c.r[0] = 0x10003u;        // COMMIT linear memory
    c.r[1] = 0u;              // addr0: kernel picks base
    c.r[2] = 0u;
    c.r[3] = 0x3000u;
    c.r[4] = 3u;
    svc(c, 0x01);
    uint32_t lin = c.r[1];

    q = CPUContext{};
    q.r[2] = lin;
    svc(q, 0x02);
    CHECK(q.r[0] == 0);
    CHECK(q.r[1] == lin);
    CHECK(q.r[4] == 7u);      // state: CONTINUOUS (linear)

    q = CPUContext{};
    q.r[2] = 0x09000000u;     // unmapped
    svc(q, 0x02);
    CHECK(q.r[4] == 0u);      // state: free
}

TEST_CASE("system config memory and shared page carry the 3DS values") {
    setup_guest();

    fab::kern::SysConfig cfg{};
    fab::kern::init_system_memory(cfg);

    CHECK(MEM_READ32(0x1FF80030u) == cfg.app_mem_type);
    CHECK(MEM_READ32(0x1FF80040u) == cfg.app_mem_size);
    CHECK(MEM_READ32(0x1FF80000u) == cfg.kernel_version);
    CHECK(MEM_READ32(0x1FF80060u) == cfg.firm_version);
    CHECK(MEM_READ32(0x1FF81004u) == 1u);
    CHECK(cfg.kernel_version == 0x022E0000u);
    CHECK(MEM_READ32(0x1FF80040u) == 0x04000000u);
}


static void thread_body_r1(CPUContext* c) { MEM_WRITE32(0x0FFE0200u, c->r[0]); }

static GuestFunc entry_resolver_r1(uint32_t addr) {
    return addr == 0x00200000u ? &thread_body_r1 : nullptr;
}

TEST_CASE("create thread runs entry and wait on thread handle joins it") {
    setup_guest();
    set_entry_resolver(entry_resolver_r1);
    CHECK(run_as_driver([] {
        CPUContext c{};
        c.r[0] = 0x30u;         // priority
        c.r[1] = 0x00200000u;   // entry
        c.r[2] = 0x1234u;       // arg
        c.r[3] = 0x0FFE0800u;   // stack top
        c.r[4] = 0;             // processor
        svc(c, 0x08);           // CreateThread
        CHECK(c.r[0] == 0);     // result ok
        MEM_WRITE32(0x0FFE0100u, c.r[1]);

        CPUContext w{};
        w.r[0] = 0xFFFFFFFFu;   // timeout low
        w.r[1] = 0x0FFE0100u;   // handles ptr
        w.r[2] = 1;             // count
        w.r[3] = 0;             // wait_all
        w.r[4] = 0xFFFFFFFFu;   // timeout high (infinite)
        svc(w, 0x25);           // WaitSynchronizationN
        CHECK(w.r[0] == 0);

        CHECK(MEM_READ32(0x0FFE0200u) == 0x1234u);
    }));
    set_entry_resolver(nullptr);
}

static void exit_body_r1(CPUContext* c) {
    MEM_WRITE32(0x0FFE0300u, 0x55u);
    svc_dispatch(c, 0x09, 0x00104B30u);          // ExitThread: never returns
    MEM_WRITE32(0x0FFE0304u, 0xAAu);            // must NEVER execute
}

TEST_CASE("exit thread stops the thread and wakes its waiter") {
    setup_guest();
    set_entry_resolver([](uint32_t addr) -> GuestFunc {
        return addr == 0x00300000u ? &exit_body_r1 : nullptr;
    });

    CHECK(run_as_driver([] {
        CPUContext c{};
        c.r[0] = 0x30u;
        c.r[1] = 0x00300000u;
        c.r[2] = 0u;
        c.r[3] = 0x0FFE0800u;
        c.r[4] = 0u;
        svc(c, 0x08);
        CHECK(c.r[0] == 0u);
        MEM_WRITE32(0x0FFE0100u, c.r[1]);

        CPUContext w{};
        w.r[0] = 0xFFFFFFFFu;
        w.r[1] = 0x0FFE0100u;
        w.r[2] = 1u;
        w.r[3] = 0u;
        w.r[4] = 0xFFFFFFFFu;
        svc(w, 0x25);
        CHECK(w.r[0] == 0u);

        CHECK(MEM_READ32(0x0FFE0300u) == 0x55u);
        CHECK(MEM_READ32(0x0FFE0304u) == 0u);
    }));

    set_entry_resolver(nullptr);
}

static void tls_body_r1(CPUContext* c) { svc_dispatch(c, 0x09, 0x00104B30u); }

TEST_CASE("thread slots are recycled across many sequential threads") {
    setup_guest();
    set_entry_resolver(
        [](uint32_t addr) -> GuestFunc { return addr == 0x00300000u ? &tls_body_r1 : nullptr; });

    CHECK(run_as_driver([] {
        for (int i = 0; i < 12; ++i) {
            CPUContext c{};
            c.r[0] = 0x30u;
            c.r[1] = 0x00300000u;
            c.r[2] = 0u;
            c.r[3] = 0x0FFE0800u;
            c.r[4] = 0u;
            svc(c, 0x08);
            CHECK(c.r[0] == 0u);

            MEM_WRITE32(0x0FFE0100u, c.r[1]);

            CPUContext w{};
            w.r[0] = 0xFFFFFFFFu;
            w.r[1] = 0x0FFE0100u;
            w.r[2] = 1u;
            w.r[3] = 0u;
            w.r[4] = 0xFFFFFFFFu;
            svc(w, 0x25);
            CHECK(w.r[0] == 0u);

            CPUContext cl{};
            cl.r[0] = MEM_READ32(0x0FFE0100u);
            svc(cl, 0x23);
            CHECK(cl.r[0] == 0u);
        }
    }));

    set_entry_resolver(nullptr);
}

TEST_CASE("semaphore release lets a wait succeed") {
    setup_guest();
    CHECK(run_as_driver([]{
        CPUContext c{};
        c.r[1] = 0;   // initial count
        c.r[2] = 2;   // max count
        svc(c, 0x15); // CreateSemaphore
        CHECK(c.r[0] == 0);
        const uint32_t h = c.r[1];
        MEM_WRITE32(0x0FFE0100u, h);

        CPUContext p{};
        p.r[0] = 0;            // timeout low (poll)
        p.r[1] = 0x0FFE0100u;  // handles ptr
        p.r[2] = 1;            // count
        p.r[3] = 0;            // wait_all
        p.r[4] = 0;            // timeout high
        svc(p, 0x25);          // WaitSynchronizationN -> should time out
        CHECK(p.r[0] == 0x09401BFEu);

        CPUContext r{};
        r.r[1] = h;
        r.r[2] = 1;            // release count
        svc(r, 0x16);          // ReleaseSemaphore
        CHECK(r.r[0] == 0);
        CHECK(r.r[1] == 0u);   // previous count

        CPUContext w{};
        w.r[0] = 0;
        w.r[1] = 0x0FFE0100u;
        w.r[2] = 1;
        w.r[3] = 0;
        w.r[4] = 0;
        svc(w, 0x25);          // WaitSynchronizationN -> should succeed now
        CHECK(w.r[0] == 0);
        CHECK(w.r[1] == 0u);   // index of the satisfied handle
    }));
}

TEST_CASE("mutex release by owner succeeds and close handle invalid fails") {
    setup_guest();
    CHECK(run_as_driver([]{
        CPUContext c{};
        c.r[1] = 1;              // initially locked
        svc(c, 0x13);            // CreateMutex
        CHECK(c.r[0] == 0);      // result OK
        const uint32_t h = c.r[1];

        CPUContext r{};
        r.r[0] = h;
        svc(r, 0x14);            // ReleaseMutex by owner
        CHECK(r.r[0] == 0);

        CPUContext cl{};
        cl.r[0] = h;
        svc(cl, 0x23);           // CloseHandle
        CHECK(cl.r[0] == 0);

        CPUContext bad{};
        bad.r[0] = h;
        svc(bad, 0x23);          // CloseHandle on closed handle
        CHECK(bad.r[0] == 0xD8E007F7u);
    }));
}

TEST_CASE("address arbiter signal with no waiters succeeds") {
    setup_guest();
    CHECK(run_as_driver([]{
        CPUContext c{};
        svc(c, 0x21);              // CreateAddressArbiter -> r1 handle
        CHECK(c.r[0] == 0);

        CPUContext a{};
        a.r[0] = c.r[1];           // handle
        a.r[1] = 0x08001000u;      // address
        a.r[2] = 0;                // ArbitrationType::Signal
        a.r[3] = 0xFFFFFFFFu;      // value (unused for Signal)
        a.r[4] = 0;                // timeout low
        a.r[5] = 0;                // timeout high
        svc(a, 0x22);              // ArbitrateAddress -> r0 result
        CHECK(a.r[0] == 0);
    }));
}

TEST_CASE("connect to port without hook stops as unimplemented svc") {
    setup_guest();
    set_ipc_hooks(nullptr, nullptr);
    MEM_WRITE8(0x0FFE0200u, 's');
    MEM_WRITE8(0x0FFE0201u, 'r');
    MEM_WRITE8(0x0FFE0202u, 'v');
    MEM_WRITE8(0x0FFE0203u, ':');
    MEM_WRITE8(0x0FFE0204u, 0);

    CPUContext c{};
    c.r[1] = 0x0FFE0200u;
    StopRecord st = run_guarded([&]{ svc_dispatch(&c, 0x2D, 0x00104B30u); });

    CHECK(st.stopped);
    CHECK(st.kind == 1);
    CHECK(st.exit_code == 4);
    CHECK(st.msg == "UNIMPL SVC 0x2D at 0x00104B30");
}

TEST_CASE("connect to port with hook returns session handle") {
    setup_guest();
    set_ipc_hooks(fake_connect, nullptr);

    const uint32_t name_addr = 0x0FFE0200u;
    const char name[] = "srv:";
    for (size_t i = 0; i <= sizeof(name) - 1; ++i) {
        MEM_WRITE8(name_addr + static_cast<uint32_t>(i), static_cast<uint8_t>(name[i]));
    }

    CPUContext c{};
    c.r[1] = name_addr;
    svc(c, 0x2D);

    CHECK(c.r[0] == 0u);
    CHECK(c.r[1] == 0x2Au);

    set_ipc_hooks(nullptr, nullptr);
}

TEST_CASE("duplicate handle and process id answer for pseudo handles") {
    setup_guest();
    CHECK(run_as_driver([]{
        CPUContext e{};
        e.r[1] = 0;
        svc(e, 0x17);
        CHECK(e.r[0] == 0);
        const uint32_t h = e.r[1];

        CPUContext s{};
        s.r[0] = h;
        svc(s, 0x18);
        CHECK(s.r[0] == 0);

        CPUContext d{};
        d.r[1] = h;
        svc(d, 0x27);
        CHECK(d.r[0] == 0);
        const uint32_t nh = d.r[1];
        CHECK(nh != h);

        MEM_WRITE32(0x0FFE0100u, nh);
        CPUContext w{};
        w.r[0] = 0;
        w.r[1] = 0x0FFE0100u;
        w.r[2] = 1;
        w.r[3] = 0;
        w.r[4] = 0;
        svc(w, 0x25);
        CHECK(w.r[0] == 0);

        CPUContext p{};
        p.r[1] = 0xFFFF8001u;
        svc(p, 0x35);
        CHECK(p.r[0] == 0);
        CHECK(p.r[1] != 0u);
    }));
}

TEST_CASE("current thread pseudo handle is waitable and times out while running") {
    setup_guest();
    bool ok = run_as_driver([]{
        CPUContext c{};
        c.r[0] = 0xFFFF8000u; // current-thread pseudo handle
        c.r[1] = 0u;          // unused
        c.r[2] = 0u;          // timeout low
        c.r[3] = 0u;          // timeout high
        svc(c, 0x24);         // WaitSynchronization1
        CHECK(c.r[0] == 0x09401BFEu); // still-alive driver thread => not signaled
    });
    CHECK(ok);
}

TEST_CASE("timer set fires and wait succeeds") {
    setup_guest();
    bool ok = run_as_driver([]{
        CPUContext t{};
        t.r[1] = 0;                 // reset type: none
        svc(t, 0x1A);               // CreateTimer
        CHECK(t.r[0] == 0);         // result OK
        const uint32_t h = t.r[1];  // timer handle

        MEM_WRITE32(0x0FFE0100u, h);

        CPUContext st{};            // SetTimer
        st.r[0] = h;
        st.r[1] = 0;                // interval low
        st.r[2] = 10000000u;        // initial low (10 ms)
        st.r[3] = 0;                // initial high
        st.r[4] = 0;                // interval high
        svc(st, 0x1B);
        CHECK(st.r[0] == 0);

        CPUContext w{};             // WaitSynchronizationN
        w.r[0] = 1000000000u;       // timeout low (1 s)
        w.r[1] = 0x0FFE0100u;       // handles ptr
        w.r[2] = 1;                 // count
        w.r[3] = 0;                 // wait_all
        w.r[4] = 0;                 // timeout high
        svc(w, 0x25);
        CHECK(w.r[0] == 0);         // signaled within timeout
    });
    CHECK(ok);
}

TEST_CASE("map memory block with address zero maps the block at its own address") {
    setup_guest();
    CHECK(run_as_driver([]{
        CPUContext b{};
        b.r[0] = 3u;          // other permission
        b.r[1] = 0x08200000u; // block address
        b.r[2] = 0x1000u;     // size
        b.r[3] = 3u;          // my permission
        svc(b, 0x1E);         // CreateMemoryBlock
        CHECK(b.r[0] == 0);

        CPUContext m{};
        m.r[0] = b.r[1];      // handle from create
        m.r[1] = 0u;          // address zero -> kernel picks block address
        m.r[2] = 3u;          // my permission
        m.r[3] = 3u;          // other permission
        svc(m, 0x1F);         // MapMemoryBlock
        CHECK(m.r[0] == 0);

        CHECK(fab::mem_is_mapped(0x08200000u));
    }));
}

TEST_CASE("shared block created without address maps at caller address and rejects a second address") {
    setup_guest();

    CPUContext b{};
    b.r[0] = 3u;      // other perms
    b.r[1] = 0u;      // no guest mapping
    b.r[2] = 0x1000u; // size
    b.r[3] = 3u;      // my perms
    svc(b, 0x1E);     // CreateMemoryBlock
    CHECK(b.r[0] == 0);

    const uint32_t h = b.r[1];
    auto shm = std::dynamic_pointer_cast<KSharedMemory>(process_handle_table().get(h));
    const bool have_shm = shm != nullptr;
    REQUIRE(have_shm);
    CHECK(shm->guest_addr() == 0u); // created without an address map

    CPUContext m{};
    m.r[0] = h;
    m.r[1] = 0x10002000u;
    m.r[2] = 3u;
    m.r[3] = 3u;
    svc(m, 0x1F);     // MapMemoryBlock
    CHECK(m.r[0] == 0);
    CHECK(shm->guest_addr() == 0x10002000u);
    CHECK(fab::mem_is_mapped(0x10002000u));

    MEM_WRITE32(0x10002000u, 0xCAFEBABEu);
    CHECK(MEM_READ32(shm->guest_addr()) == 0xCAFEBABEu);

    CPUContext m2{};
    m2.r[0] = h;
    m2.r[1] = 0x10003000u; // second address must be rejected
    m2.r[2] = 3u;
    m2.r[3] = 3u;
    svc(m2, 0x1F);
    CHECK(m2.r[0] == 0xD8E007FDu);
    CHECK(shm->guest_addr() == 0x10002000u);

    CPUContext m3{}; // remapping the same address succeeds
    m3.r[0] = h;
    m3.r[1] = 0x10002000u;
    svc(m3, 0x1F);
    CHECK(m3.r[0] == 0);
}

TEST_CASE("kernel-side shared block helper starts unmapped") {
    auto hle = create_shared_memory(0x1000u, 3u, 3u);
    const bool have_hle = hle != nullptr;
    REQUIRE(have_hle);
    CHECK(hle->guest_addr() == 0u);
    CHECK(hle->size() == 0x1000u);
    CHECK(!create_shared_memory(0x1001u, 3u, 3u));
}

TEST_CASE("shared page record date time and update tick match GetSystemTick") {
    setup_guest();
    fab::kern::SysConfig cfg{};
    fab::kern::init_system_memory(cfg);

    CHECK(fab::mem_is_mapped(0x1FF81000u));

    // Take the selector BEFORE the update: the refresh writes the inactive record.
    const uint32_t before = MEM_READ32(0x1FF81000u) & 1u;
    fab::kern::update_shared_page_time();

    const uint32_t rec = (before ^ 1u) ? 0x1FF81040u : 0x1FF81020u;
    const uint64_t date = (uint64_t(MEM_READ32(rec + 4u)) << 32) | MEM_READ32(rec + 0u);
    const uint64_t upd  = (uint64_t(MEM_READ32(rec + 12u)) << 32) | MEM_READ32(rec + 8u);

    // ms since 1900-01-01 must be past ~2000-01-01.
    CHECK(date > 2208988800000ull);

    const uint64_t now = fab::kern::system_tick_now();
    CHECK(now >= upd);
    CHECK(now - upd < 268111856ull);
}

TEST_CASE("first time-slice rotation of each thread is logged exactly once") {
    struct Shared {
        std::mutex mtx;
        std::vector<std::string> lines;
        std::shared_ptr<std::atomic<int>> finished = std::make_shared<std::atomic<int>>(0);
        KThread* drv = nullptr;
        KThread* a   = nullptr;
        KThread* b   = nullptr;
    };
    auto shared = std::make_shared<Shared>();

    fab::kern::set_log_sink([shared](const std::string& line) {
        std::lock_guard<std::mutex> lk(shared->mtx);
        shared->lines.push_back(line);
    });

    auto body = [shared](KThread*) {
        const auto start = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(40)) {
            const auto spin_start = std::chrono::steady_clock::now();
            while (std::chrono::steady_clock::now() - spin_start < std::chrono::milliseconds(3)) {
            }
            fab::kern::Scheduler::get().safe_point();
        }
        if (shared->finished->fetch_add(1) + 1 == 2 && shared->drv != nullptr) {
            fab::kern::Scheduler::get().wake(shared->drv);
        }
    };

    auto driver = [shared, body]() {
        shared->drv = fab::kern::Scheduler::get().current();
        shared->a   = fab::kern::Scheduler::get().spawn(0x20, 0, body);
        shared->b   = fab::kern::Scheduler::get().spawn(0x20, 0, body);
        fab::kern::Scheduler::get().block_current();
    };

    const bool ok = run_as_driver(driver, std::chrono::milliseconds(1000));

    fab::kern::set_log_sink({});

    REQUIRE(ok);
    REQUIRE(shared->a != nullptr);
    REQUIRE(shared->b != nullptr);

    const int idA = shared->a->id;
    const int idB = shared->b->id;
    CHECK(idA != 0);
    CHECK(idB != 0);
    CHECK(idA != idB);

    std::vector<std::string> rotations;
    {
        std::lock_guard<std::mutex> lk(shared->mtx);
        for (const auto& line : shared->lines) {
            if (line.find("first time-slice rotation") != std::string::npos) {
                rotations.push_back(line);
            }
        }
    }

    CHECK(rotations.size() == 2);

    const std::string expectA = "SCHED thread " + std::to_string(idA) + " first time-slice rotation (priority 0x20)";
    const std::string expectB = "SCHED thread " + std::to_string(idB) + " first time-slice rotation (priority 0x20)";

    CHECK(std::find(rotations.begin(), rotations.end(), expectA) != rotations.end());
    CHECK(std::find(rotations.begin(), rotations.end(), expectB) != rotations.end());
}

TEST_CASE("svc trace lines carry the id of the guest thread that made the call") {
    setup_guest();

    auto lines = std::make_shared<std::vector<std::string>>();
    auto mtx   = std::make_shared<std::mutex>();

    set_log_sink([lines, mtx](const std::string& line) {
        std::lock_guard<std::mutex> lk(*mtx);
        lines->push_back(line);
    });
    g_trace_svc = true;

    auto child   = std::make_shared<KThread*>(nullptr);
    int32_t child_id = -1;

    bool ok = run_as_driver([&] {
        KThread* drv = Scheduler::get().current();
        *child = Scheduler::get().spawn(0x20, 0, [drv](KThread*) {
            CPUContext c{};
            svc(c, 0x28);
            Scheduler::get().wake(drv);
        });
        child_id = (*child)->id;
        Scheduler::get().block_current();
    });

    g_trace_svc = false;
    set_log_sink(nullptr);

    REQUIRE(ok);
    REQUIRE(child_id != 0);

    const std::string prefix = "[t" + std::to_string(child_id) + "] SVC 0x28 ";

    size_t matches = 0;
    {
        std::lock_guard<std::mutex> lk(*mtx);
        for (const auto& l : *lines) {
            if (l.rfind(prefix, 0) == 0) ++matches;
        }
    }

    REQUIRE(matches == 1u);
}

TEST_CASE("system memory init maps the whole VRAM aperture") {
    setup_guest();

    fab::kern::SysConfig cfg{};
    fab::kern::init_system_memory(cfg);

    CHECK(fab::mem_is_mapped(fab::kern::kVramBase));
    CHECK(fab::mem_is_mapped(fab::kern::kVramBase + fab::kern::kVramSize - 4u));

    MEM_WRITE32(fab::kern::kVramBase, 0xA5A5A5A5u);
    MEM_WRITE32(fab::kern::kVramBase + fab::kern::kVramSize - 4u, 0xA5A5A5A5u);

    CHECK(MEM_READ32(fab::kern::kVramBase) == 0xA5A5A5A5u);
    CHECK(MEM_READ32(fab::kern::kVramBase + fab::kern::kVramSize - 4u) == 0xA5A5A5A5u);
}
