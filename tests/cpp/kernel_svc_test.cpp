#include "doctest/doctest.h"
#include <atomic>
#include <chrono>
#include <csetjmp>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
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

TEST_CASE("control_memory commits heap and query reports it") {
    setup_guest();

    CPUContext c{};
    // SVC 0x01 ControlMemory: r0 = operation (3 = COMMIT), no linear flag,
    // addr0 = 0x08000000, addr1 = 0, size = 0x2000.
    c.r[0]  = 3;          // operation: Commit
    c.r[1]  = 0x08000000; // address 0
    c.r[2]  = 0;          // address 1 (unused)
    c.r[3]  = 0x2000;     // size
    c.r[13] = 0x0FFE0800; // scratch stack top

    MEM_WRITE32(0x0FFE0800, 3); // [sp+0] = permissions

    svc(c, 0x01);

    CHECK(c.r[0] == 0);            // result code: success
    CHECK(c.r[1] == 0x08000000);   // resulting base address

    MemRegion mr{};
    CHECK(query_memory(0x08000000, &mr) == 0);
    CHECK(mr.base == 0x08000000);
    CHECK(mr.size >= 0x2000);
    CHECK(mr.state != 0);          // region is mapped/committed
}

TEST_CASE("linear commit returns linear address and va_to_pa maps it") {
    using namespace fab::kern;

    setup_guest();

    CPUContext c{};
    c.r[0] = 0x10003;              // COMMIT | LINEAR region flag
    c.r[1] = 0;                    // addr0
    c.r[2] = 0;                    // addr1
    c.r[3] = 0x3000;               // size
    c.r[13] = 0x0FFE0800;          // scratch stack top
    MEM_WRITE32(0x0FFE0800, 3);    // permissions at [sp+0]

    svc(c, 0x01);                  // ControlMemory

    CHECK(c.r[0] == 0);            // success
    const uint32_t va = c.r[1];    // resulting base address

    CHECK(va >= kLinearBase);
    CHECK(va < kLinearBase + kLinearSize);

    const uint32_t pa = va_to_pa(va);
    CHECK(pa == va - kLinearBase + kLinearPhysBase);
    CHECK(pa_to_va(pa) == va);

    // identity region: low addresses map 1:1
    CHECK(va_to_pa(0x00100000u) == 0);
}

TEST_CASE("event signal then wait returns index zero") {
    setup_guest();

    CHECK(run_as_driver([]{
        CPUContext c{};
        c.r[0] = 0;              // OneShot reset type
        c.r[13] = 0x0FFE0800;
        MEM_WRITE32(0x0FFE0800, 0);
        svc(c, 0x17);            // CreateEvent
        CHECK(c.r[0] == 0);
        uint32_t h = c.r[1];

        CPUContext s{};
        s.r[0] = h;
        svc(s, 0x18);            // SignalEvent
        CHECK(s.r[0] == 0);

        MEM_WRITE32(0x0FFE0100, h);

        CPUContext w{};
        w.r[0] = 0x0FFE0100;     // handles array pointer
        w.r[1] = 1;              // count
        w.r[2] = 0;              // wait_all = false
        w.r[3] = 0;              // timeout low word (ns)
        w.r[13] = 0x0FFE0800;
        MEM_WRITE32(0x0FFE0800, 0); // timeout high word at [sp+0]
        svc(w, 0x25);            // WaitSynchronizationN
        CHECK(w.r[0] == 0);
        CHECK(w.r[1] == 0);      // first handle satisfied the wait
    }));
}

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


static void thread_body(CPUContext* c) { MEM_WRITE32(0x0FFE0200u, c->r[0]); }
static GuestFunc entry_resolver(uint32_t addr) { return addr == 0x00200000u ? &thread_body : nullptr; }

TEST_CASE("create thread runs entry and wait on thread handle joins it") {
    setup_guest();
    set_entry_resolver(entry_resolver);
    CHECK(run_as_driver([]{
        MEM_WRITE32(0x0FFE0800u, 0u);
        CPUContext c{};
        c.r[13] = 0x0FFE0800u;
        c.r[0] = 0x00200000u;
        c.r[1] = 0x1234u;
        c.r[2] = 0x0FFE0800u;
        c.r[3] = 0x30u;
        svc(c, 0x08);
        CHECK(c.r[0] == 0u);
        MEM_WRITE32(0x0FFE0100u, c.r[1]);

        CPUContext w{};
        w.r[13] = 0x0FFE0800u;
        w.r[0] = 0x0FFE0100u;
        w.r[1] = 1u;
        w.r[2] = 0u;
        w.r[3] = 0xFFFFFFFFu;
        svc(w, 0x25);
        CHECK(w.r[0] == 0u);

        CHECK(MEM_READ32(0x0FFE0200u) == 0x1234u);
    }));
    set_entry_resolver(nullptr);
}

static void exit_body(CPUContext* c) {
    MEM_WRITE32(0x0FFE0300u, 0x55u);
    svc_dispatch(c, 0x09, 0x00104B30u);          // ExitThread: never returns
    MEM_WRITE32(0x0FFE0304u, 0xAAu);            // must NEVER execute
}

TEST_CASE("exit thread stops the thread and wakes its waiter") {
    setup_guest();
    set_entry_resolver([](uint32_t addr) -> GuestFunc {
        return addr == 0x00300000u ? &exit_body : nullptr;
    });
    CHECK(run_as_driver([]{
        CPUContext c{};
        c.r[13] = 0x0FFE0800;
        c.r[0] = 0x00300000u;
        c.r[1] = 0;
        c.r[2] = 0x0FFE0800;
        c.r[3] = 0x30;
        MEM_WRITE32(0x0FFE0800, 0);
        svc(c, 0x08);                            // create/start thread
        CHECK(c.r[0] == 0);
        MEM_WRITE32(0x0FFE0100, c.r[1]);         // publish handle
        CPUContext w{};
        w.r[13] = 0x0FFE0800;
        w.r[0] = 0x0FFE0100u;
        w.r[1] = 1;
        w.r[2] = 0;
        w.r[3] = 0xFFFFFFFFu;
        svc(w, 0x25);                            // wait on the exiting thread
        CHECK(w.r[0] == 0);
        CHECK(MEM_READ32(0x0FFE0300u) == 0x55u); // body ran
        CHECK(MEM_READ32(0x0FFE0304u) == 0u);    // post-exit code never ran
    }));
    set_entry_resolver(nullptr);
}

TEST_CASE("wait with zero timeout on unsignalled event reports timeout code") {
    setup_guest();
    CHECK(run_as_driver([]{
        CPUContext c{};
        c.r[0] = 0;                 // OneShot
        c.r[13] = 0x0FFE0800;
        MEM_WRITE32(0x0FFE0800, 0);
        svc(c, 0x17);               // CreateEvent
        CHECK(c.r[0] == 0);
        MEM_WRITE32(0x0FFE0100, c.r[1]);

        CPUContext w{};
        w.r[0] = 0x0FFE0100;        // handles ptr
        w.r[1] = 1;                 // count
        w.r[2] = 0;                 // wait_all
        w.r[3] = 0;                 // timeout low (poll)
        w.r[13] = 0x0FFE0800;
        MEM_WRITE32(0x0FFE0800, 0); // timeout high at [sp+0]
        svc(w, 0x25);               // WaitSynchronizationN
        CHECK(w.r[0] == 0x09401BFEu);
    }));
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

TEST_CASE("semaphore release lets a wait succeed") {
    setup_guest();
    CHECK(run_as_driver([]{
        CPUContext c{}; c.r[13] = 0x0FFE0800; MEM_WRITE32(0x0FFE0800, 0);
        c.r[0] = 0; c.r[1] = 2; svc(c, 0x15);
        const uint32_t hnd = c.r[1]; MEM_WRITE32(0x0FFE0100, hnd);
        CPUContext p{}; p.r[13] = 0x0FFE0800; MEM_WRITE32(0x0FFE0800, 0);
        p.r[0] = 0x0FFE0100; p.r[1] = 1; p.r[2] = 0; p.r[3] = 0; svc(p, 0x25);
        CHECK(p.r[0] == 0x09401BFEu);
        CPUContext r{}; r.r[13] = 0x0FFE0800; MEM_WRITE32(0x0FFE0800, 0);
        r.r[0] = hnd; r.r[1] = 1; svc(r, 0x16);
        CHECK(r.r[0] == 0u);
        CPUContext w{}; w.r[13] = 0x0FFE0800; MEM_WRITE32(0x0FFE0800, 0);
        w.r[0] = 0x0FFE0100; w.r[1] = 1; w.r[2] = 0; w.r[3] = 0; svc(w, 0x25);
        CHECK(w.r[0] == 0u);
        CHECK(w.r[1] == 0u);
    }));
}

TEST_CASE("mutex release by owner succeeds and close handle invalid fails") {
    setup_guest();
    CHECK(run_as_driver([]{
        CPUContext c{};
        c.r[0] = 1;              // initially owned by caller
        svc(c, 0x13);            // CreateMutex
        CHECK(c.r[0] == 0);      // success
        uint32_t h = c.r[1];     // handle

        CPUContext r{};
        r.r[0] = h;
        svc(r, 0x14);            // ReleaseMutex by owner
        CHECK(r.r[0] == 0);      // success

        CPUContext cl{};
        cl.r[0] = h;
        svc(cl, 0x23);           // CloseHandle
        CHECK(cl.r[0] == 0);     // success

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
        svc(c, 0x21);                       // CreateAddressArbiter
        CHECK(c.r[0] == 0);
        uint32_t h = c.r[1];

        CPUContext a{};
        a.r[0]  = h;                        // handle
        a.r[1]  = 0x08001000u;              // address
        a.r[2]  = 0;                        // ArbitrationType::Signal
        a.r[3]  = 0xFFFFFFFFu;              // value: all waiters
        a.r[13] = 0x0FFE0800;               // stack top

        MEM_WRITE32(0x0FFE0800, uint32_t{0});   // timeout low
        MEM_WRITE32(0x0FFE0804, uint32_t{0});   // timeout high

        svc(a, 0x22);                       // ArbitrateAddress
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
    c.r[0] = 0x0FFE0200u;
    StopRecord st = run_guarded([&] { svc_dispatch(&c, 0x2D, 0x00104B30u); });
    CHECK(st.stopped);
    CHECK(st.kind == 1);
    CHECK(st.exit_code == 4);
    CHECK(st.msg == "UNIMPL SVC 0x2D at 0x00104B30");
}

static uint32_t fake_connect(const std::string& name, uint32_t* out_handle) {
    if (name == "srv:") {
        *out_handle = 0x2A;
        return 0;
    }
    return 0xD8E007F7u;
}

TEST_CASE("connect to port with hook returns session handle") {
    setup_guest();
    fab::kern::set_ipc_hooks(fake_connect, nullptr);

    const uint32_t name_addr = 0x0FFE0200u;
    for (const char* p = "srv:"; *p != '\0'; ++p) {
        MEM_WRITE8(name_addr + static_cast<uint32_t>(p - "srv:"),
                   static_cast<uint8_t>(*p));
    }
    MEM_WRITE8(name_addr + 4u, 0u);

    CPUContext c{};
    c.r[0] = name_addr;
    svc(c, 0x2D);

    CHECK(c.r[0] == 0);
    CHECK(c.r[1] == 0x2Au);

    fab::kern::set_ipc_hooks(nullptr, nullptr);
}

TEST_CASE("duplicate handle and process id answer for pseudo handles") {
    setup_guest();
    CHECK(run_as_driver([]{
        CPUContext c{};
        MEM_WRITE32(0x0FFE0800u, 0u);
        c.r[13] = 0x0FFE0800u;
        c.r[0] = 0u; svc(c, 0x17u); CHECK(c.r[0] == 0u); const uint32_t h = c.r[1];
        c.r[0] = h; svc(c, 0x18u); CHECK(c.r[0] == 0u);
        c.r[0] = h; svc(c, 0x27u); CHECK(c.r[0] == 0u); const uint32_t d = c.r[1]; CHECK(d != h);
        MEM_WRITE32(0x0FFE0100u, d);
        c.r[0] = 0x0FFE0100u; c.r[1] = 1u; c.r[2] = 0u; c.r[3] = 0u; svc(c, 0x25u); CHECK(c.r[0] == 0u);
        c.r[0] = 0xFFFF8001u; svc(c, 0x35u); CHECK(c.r[0] == 0u); CHECK(c.r[1] != 0u);
    }));
}

TEST_CASE("system memory init maps config and shared pages") {
    setup_guest();

    SysConfig cfg{};
    init_system_memory(cfg);

    CHECK(fab::mem_is_mapped(0x1FF80000u));
    CHECK(fab::mem_is_mapped(0x1FF81000u));
}

TEST_CASE("current thread pseudo handle is waitable and times out while running") {
    setup_guest();

    const uint32_t kPseudoHandle = 0xFFFF8000u; // current thread
    const uint32_t kTimeoutErr   = 0x09401BFEu; // Timeout, thread still alive

    bool ok = run_as_driver([] {
        CPUContext c{};
        c.r[0] = 0xFFFF8000u; // handle: current thread pseudo handle
        c.r[1] = 0u;          // timeout low
        c.r[2] = 0u;          // timeout high -> poll, no blocking
        svc(c, 0x24);         // WaitSynchronization1
        CHECK(c.r[0] == 0x09401BFEu);
    });

    REQUIRE(ok);
}

TEST_CASE("timer set fires and wait succeeds") {
    setup_guest();
    CHECK(run_as_driver([]{
        CPUContext c{};
        c.r[0] = 0;                 // OneShot reset type
        c.r[13] = 0x0FFE0800;       // stack top
        MEM_WRITE32(0x0FFE0800, 0);
        svc(c, 0x1A);               // CreateTimer
        CHECK(c.r[0] == 0);
        uint32_t h = c.r[1];
        MEM_WRITE32(0x0FFE0100, h);

        CPUContext t{};             // SetTimer: initial 10 ms, interval 0
        t.r[0] = h;
        t.r[1] = 10000000u;         // initial low
        t.r[2] = 0;                 // initial high
        t.r[3] = 0;                 // interval low
        t.r[13] = 0x0FFE0800;
        MEM_WRITE32(0x0FFE0800, 0); // interval high at [sp+0]
        svc(t, 0x1B);
        CHECK(t.r[0] == 0);

        CPUContext w{};             // WaitSynchronizationN with 1 s timeout
        w.r[0] = 0x0FFE0100;        // handles ptr
        w.r[1] = 1;                 // count
        w.r[2] = 0;                 // wait_all = false
        w.r[3] = 1000000000u;       // timeout low
        w.r[13] = 0x0FFE0800;
        MEM_WRITE32(0x0FFE0800, 0); // timeout high at [sp+0]
        svc(w, 0x25);
        CHECK(w.r[0] == 0);
    }));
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
