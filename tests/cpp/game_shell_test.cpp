#include "doctest/doctest.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>
#include <thread>

#include "fabstyle/cpu_context.h"
#include "fabstyle/dispatch.h"
#include "fabstyle/guest_control.h"
#include "fabstyle/mem.h"
#include "game/guest.hpp"
#include "game/screens.hpp"
#include "runtime/memory.hpp"

using fab::GuestRunner;
using fab::GuestState;
using fab::ScreenLayout;
using fab::ScreenRect;

const FuncEntry g_func_table[] = {{0u, nullptr}};
const size_t g_func_count = 0;

namespace {

std::atomic<int> g_loops{0};

void svc_halt_guest(CPUContext* c) {
    c->r[0] = 0x0FFFFFE8u;
    svc_dispatch(c, 0x03, 0x00104B30u);
}

void looping_guest(CPUContext* c) {
    for (int i = 0; i < 200; ++i) {
        fab_safe_point();
        g_loops.fetch_add(1);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    svc_dispatch(c, 0x21, 0x00104B30u);
}

std::atomic<bool> g_spin_stop{false};

void spinning_guest(CPUContext* c) {
    while (!g_spin_stop.load()) {
        fab_safe_point();
        g_loops.fetch_add(1);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    svc_dispatch(c, 0x21, 0x00104B30u);
}

void unimpl_guest(CPUContext*) {
    fab_unimplemented(0xE7F000F0u);
}

void thumb_guest(CPUContext*) {
    fab_fatal_thumb(0x00001000u);
}

void unmapped_guest(CPUContext*) {
    volatile uint32_t v = MEM_READ32(0x50000000u);
    (void)v;
}

bool inside(const ScreenRect& r, int w, int h) {
    return r.x >= 0 && r.y >= 0 && r.x + r.w <= w && r.y + r.h <= h;
}

bool overlaps(const ScreenRect& a, const ScreenRect& b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

}  // namespace

TEST_CASE("layout_vertical_fits_and_keeps_aspect") {
    auto r = fab::layout_screens(ScreenLayout::Vertical, 1200, 720);
    CHECK(inside(r.top, 1200, 720));
    CHECK(inside(r.bottom, 1200, 720));
    CHECK_FALSE(overlaps(r.top, r.bottom));
    CHECK(std::abs(r.top.w - r.top.h * 400.0 / 240.0) <= 1.0);
    CHECK(std::abs(r.bottom.w - r.bottom.h * 320.0 / 240.0) <= 1.0);
}

TEST_CASE("layout_side_by_side") {
    auto r = fab::layout_screens(ScreenLayout::Side, 1440, 480);
    CHECK(inside(r.top, 1440, 480));
    CHECK(inside(r.bottom, 1440, 480));
    CHECK_FALSE(overlaps(r.top, r.bottom));
    CHECK(r.top.y == r.bottom.y);
    CHECK(std::abs(r.top.w - r.top.h * 400.0 / 240.0) <= 1.0);
    CHECK(std::abs(r.bottom.w - r.bottom.h * 320.0 / 240.0) <= 1.0);
}

TEST_CASE("layout_top_only_hides_bottom") {
    auto r = fab::layout_screens(ScreenLayout::TopOnly, 1200, 720);
    CHECK(inside(r.top, 1200, 720));
    CHECK(r.top.w > 0);
    CHECK(r.bottom.w == 0);
    CHECK(r.bottom.h == 0);
}

TEST_CASE("layout_tiny_window_never_negative") {
    const int sizes[][2] = {{0, 0}, {1, 1}, {-5, 3}, {3, -5}};
    for (auto& s : sizes) {
        auto r = fab::layout_screens(ScreenLayout::Vertical, s[0], s[1]);
        for (const ScreenRect* rc : {&r.top, &r.bottom}) {
            CHECK(rc->x >= 0);
            CHECK(rc->y >= 0);
            CHECK(rc->w >= 0);
            CHECK(rc->h >= 0);
        }
    }
}

TEST_CASE("guest_runner_reports_halt_message") {
    CPUContext ctx{};
    GuestRunner runner;
    runner.start(ctx, svc_halt_guest);
    runner.join();
    auto st = runner.status();
    CHECK(st.state == GuestState::Halted);
    CHECK(st.exit_code == 0);
    CHECK(st.message == "ExitProcess");
}

TEST_CASE("pause_then_resume_lets_guest_continue") {
    g_loops = 0;
    CPUContext ctx{};
    GuestRunner runner;
    runner.start(ctx, looping_guest);
    while (g_loops.load() < 3) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    runner.pause();
    CHECK(runner.paused());
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    const int a = g_loops.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    CHECK(g_loops.load() == a);
    runner.resume();
    runner.join();
    CHECK(g_loops.load() == 200);
    CHECK(runner.status().state == GuestState::Halted);
}

GuestRunner* g_next_runner = nullptr;
CPUContext* g_next_ctx = nullptr;

void starting_guest(CPUContext*) {
    g_next_runner->start(*g_next_ctx, spinning_guest);
    // return only once the next runner is running, so this runner exits after that start
    while (g_loops.load() < 1) std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

TEST_CASE("runner_exiting_after_next_runner_started_keeps_pause_working") {
    g_loops = 0;
    g_spin_stop = false;

    CPUContext ca{}, cb{};
    GuestRunner a, b;

    g_next_runner = &b;
    g_next_ctx = &cb;

    a.start(ca, starting_guest);
    a.join();

    for (int i = 0; i < 2000 && g_loops.load() < 3; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(g_loops.load() >= 3);

    b.pause();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const int n = g_loops.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(g_loops.load() == n);

    g_spin_stop = true;
    b.resume();
    b.join();
}

TEST_CASE("guest_fault_is_reported_and_process_survives") {
    REQUIRE(fab::mem_init());
    fab::fault_install(nullptr);
    CPUContext ctx{};
    GuestRunner runner;
    runner.start(ctx, unmapped_guest);
    runner.join();
    auto st = runner.status();
    CHECK(st.state == GuestState::Faulted);
    CHECK(st.message.rfind("GUEST FAULT", 0) == 0);
    CHECK(st.exit_code == 5);
    CHECK(st.message.find("addr=0x50000000") != std::string::npos);
}

TEST_CASE("unimplemented_instruction_exits_4") {
    CPUContext ctx{};
    GuestRunner runner;
    runner.start(ctx, unimpl_guest);
    runner.join();
    auto st = runner.status();
    CHECK(st.state == GuestState::Faulted);
    CHECK(st.exit_code == 4);
    CHECK(st.message == "unimplemented insn 0xE7F000F0");
}

TEST_CASE("thumb_target_exits_4") {
    CPUContext ctx{};
    GuestRunner runner;
    runner.start(ctx, thumb_guest);
    runner.join();
    auto st = runner.status();
    CHECK(st.state == GuestState::Faulted);
    CHECK(st.exit_code == 4);
    CHECK(st.message == "unimplemented: thumb at 0x00001000");
}

#include "runtime/kernel/kthread.hpp"
#include "runtime/kernel/memory_mgr.hpp"
#include "runtime/kernel/objects.hpp"
#include "runtime/kernel/scheduler.hpp"
#include "runtime/kernel/svc.hpp"
#include "runtime/kernel/handles.hpp"

namespace {

const uint32_t kSecondaryEntry = 0x00104100u;
const uint32_t kMainPc         = 0x00104200u;

void secondary_exit_guest(CPUContext* c) {
    svc_dispatch(c, 0x7F, kSecondaryEntry);
}

GuestFunc resolve_entry(uint32_t addr) {
    return addr == kSecondaryEntry ? &secondary_exit_guest : nullptr;
}

void main_guest(CPUContext* c) {
    static fab::kern::KThread main_thread{};
    main_thread.id        = 1;
    main_thread.priority  = 0x30;
    main_thread.processor = 0;
    main_thread.ctx       = *c;
    if (main_thread.ctx.tls == 0u) {
        main_thread.ctx.tls = 0x1FF82000u;
    }

    fab::kern::Scheduler::get().adopt_current(&main_thread);

    // SVC 0x08 CreateThread: r0 priority, r1 entry, r2 arg, r3 stack top, r4 processor.
    c->r[0] = 0x30u;
    c->r[1] = kSecondaryEntry;
    c->r[2] = 0u;
    c->r[3] = 0x00106000u;
    c->r[4] = 0u;
    svc_dispatch(c, 0x08, kMainPc);

    // SVC 0x17 CreateEvent: r1 reset type (0 == OneShot), out r1 = handle.
    c->r[1] = 0u;
    svc_dispatch(c, 0x17, kMainPc);
    const uint32_t event_handle = c->r[1];

    // SVC 0x24 WaitSynchronization1 with an infinite timeout: nothing ever signals it.
    c->r[0] = event_handle;
    c->r[2] = 50000000u;
    c->r[3] = 0u;
    svc_dispatch(c, 0x24, kMainPc);

    // Unreachable: the run must already have ended when the secondary thread exited.
    c->r[1] = 0u;
}

} // namespace

TEST_CASE("secondary thread fault ends the run with its exit code and does not hang") {
    fab::mem_init();

    if (!fab::mem_is_mapped(0x1FF82000u)) {
        fab::mem_map(0x1FF82000u, 0x1000u, true); // TLS page.
    }
    if (!fab::mem_is_mapped(0x00106000u - 0x1000u)) {
        fab::mem_map(0x00106000u - 0x1000u, 0x1000u, true); // secondary stack page.
    }

    fab::kern::reset_objects_for_tests();
    fab::kern::reset_memory_for_tests();
    fab::kern::reset_svc_for_tests();
    fab::kern::Scheduler::get().reset_for_tests();
    fab::kern::set_entry_resolver(&resolve_entry);

    CPUContext ctx{};
    ctx.tls = 0x1FF82000u;

    fab::GuestRunner runner;
    runner.start(ctx, &main_guest);

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (runner.status().state == fab::GuestState::Running &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    CHECK(runner.status().state == fab::GuestState::Faulted);
    CHECK(runner.status().exit_code == 4);
    // Let the blocked guest threads time out and exit before the next test.
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
}

#include "game/frame_loop.hpp"
#include <string>

namespace {

std::string captured;
int captured_kind = -1;
int captured_code = -1;

void capture_sink(int kind, int exit_code, const char* msg) {
    captured_kind = kind;
    captured_code = exit_code;
    captured = msg ? msg : "";
}

} // namespace

TEST_CASE("frame loop reports M2 after N consecutive vblank waits of the gsp event on one thread") {
    captured.clear();
    captured_kind = -1;
    captured_code = -1;
    fab::kern::clear_stop();
    fab::kern::set_process_stop_sink(&capture_sink);

    fab::FrameLoop fl(3, [](uint32_t h) { return h == 7u; });

    uint32_t h_gsp[1] = {7u};
    uint32_t h_other[1] = {9u};

    fl.on_wait_wake(1, 0x100u, h_gsp, 1, 0);
    CHECK_FALSE(fl.reached());
    CHECK(captured_kind == -1);

    // Non-GSP event must not count toward the consecutive run.
    fl.on_wait_wake(1, 0x104u, h_other, 1, 0);
    CHECK(fl.count() == 1u);

    fl.on_wait_wake(1, 0x104u, h_gsp, 1, 0);
    CHECK(fl.count() == 2u);

    fl.on_wait_wake(1, 0x108u, h_gsp, 1, 0);
    CHECK(fl.reached());
    CHECK(captured_kind == FAB_STOP_HALTED);
    CHECK(captured_code == 0);
    CHECK(captured == "M2: frame loop reached (3 vblank waits) thread=1 pc=0x00000108");

    fab::kern::set_process_stop_sink(nullptr);
}

#include "runtime/loader.hpp"
#include <vector>

TEST_CASE("loader maps the stack size from the exheader below the initial stack pointer") {
    fab::mem_init();

    fab::ExHeaderInfo eh{};
    eh.text_addr   = 0x00100000u;
    eh.text_size   = 0x1000u;
    eh.rodata_addr = 0x00101000u;
    eh.rodata_size = 0x1000u;
    eh.data_addr   = 0x00102000u;
    eh.data_size   = 0x1000u;
    eh.bss_size    = 0x1000u;
    eh.stack_size  = 0x8000u;

    std::vector<uint8_t> code(0x3000u, 0u);
    CPUContext ctx{};

    CHECK(fab::load_code(code, eh, ctx));
    CHECK(ctx.r[13] == 0x10000000u);
    CHECK(fab::mem_is_mapped(0x10000000u - 0x8000u));
    CHECK(fab::mem_is_mapped(0x10000000u - 0x1000u));
}

#include <atomic>
#include "runtime/kernel/kthread.hpp"
#include "runtime/kernel/scheduler.hpp"

namespace {

const uint32_t kPingPongEntry = 0x00104300u;
const uint32_t kPingPongMainPc = 0x00104400u;
constexpr int kRounds = 200;

std::atomic<int> g_pings{0};
std::atomic<int> g_pongs{0};

void pong_guest(CPUContext* c) {
    const uint32_t ha = c->r[0] >> 16;
    const uint32_t hb = c->r[0] & 0xFFFFu;
    for (int i = 0; i < kRounds; ++i) {
        c->r[0] = ha;
        c->r[2] = 0xFFFFFFFFu;
        c->r[3] = 0xFFFFFFFFu;
        svc_dispatch(c, 0x24, kPingPongEntry);
        c->r[0] = hb;
        svc_dispatch(c, 0x18, kPingPongEntry);
        g_pongs.fetch_add(1);
    }
}

void pingpong_main_guest(CPUContext* c) {
    static fab::kern::KThread pp_main{};
    pp_main.id = 1;
    pp_main.priority = 0x30;
    pp_main.processor = 0;
    pp_main.ctx = *c;
    fab::kern::Scheduler::get().adopt_current(&pp_main);

    c->r[1] = 0u;
    svc_dispatch(c, 0x17, kPingPongMainPc);
    const uint32_t ha = c->r[1];

    c->r[1] = 0u;
    svc_dispatch(c, 0x17, kPingPongMainPc);
    const uint32_t hb = c->r[1];

    c->r[0] = 0x30u;
    c->r[1] = kPingPongEntry;
    c->r[2] = (ha << 16) | hb;
    c->r[3] = 0x00106000u;
    c->r[4] = 0u;
    svc_dispatch(c, 0x08, kPingPongMainPc);

    for (int i = 0; i < kRounds; ++i) {
        c->r[0] = ha;
        svc_dispatch(c, 0x18, kPingPongMainPc);
        g_pings.fetch_add(1);
        c->r[0] = hb;
        c->r[2] = 0xFFFFFFFFu;
        c->r[3] = 0xFFFFFFFFu;
        svc_dispatch(c, 0x24, kPingPongMainPc);
    }
}

GuestFunc resolve_pingpong(uint32_t addr) {
    return (addr == kPingPongEntry) ? &pong_guest : nullptr;
}

} // namespace

TEST_CASE("pause with secondary threads ping-ponging events does not deadlock and the count continues") {
    fab::mem_init();
    if (!fab::mem_is_mapped(0x1FF82000u)) {
        fab::mem_map(0x1FF82000u, 0x1000u, true);
    }
    if (!fab::mem_is_mapped(0x00106000u - 0x1000u)) {
        fab::mem_map(0x00106000u - 0x1000u, 0x1000u, true);
    }

    fab::kern::reset_objects_for_tests();
    fab::kern::reset_memory_for_tests();
    fab::kern::reset_svc_for_tests();
    fab::kern::Scheduler::get().reset_for_tests();
    fab::kern::set_entry_resolver(&resolve_pingpong);

    g_pings = 0;
    g_pongs = 0;

    CPUContext ctx{};
    ctx.tls = 0x1FF82000u;

    fab::GuestRunner runner;
    runner.start(ctx, &pingpong_main_guest);

    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    runner.pause();
    CHECK(runner.paused());

    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const int frozen = g_pings.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(g_pings.load() - frozen <= 1);

    runner.resume();

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (runner.status().state == fab::GuestState::Running &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    CHECK(runner.status().state == fab::GuestState::Halted);
    CHECK(g_pings.load() == kRounds);
    CHECK(g_pongs.load() == kRounds);
}

namespace {

constexpr uint32_t kPauseEntry  = 0x00104500u;
constexpr uint32_t kPauseMainPc = 0x00104600u;

std::atomic<int>  g_pause_n[2]{};
std::atomic<bool> g_pause_stop{false};

void pause_spin_guest(CPUContext* c) {
    int idx = static_cast<int>(c->r[0]);
    if (idx < 0 || idx > 1) { idx = 0; }   // defensive: only two counters exist
    while (!g_pause_stop.load()) {
        fab_safe_point();
        g_pause_n[idx].fetch_add(1);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (idx == 0) { svc_halt_guest(c); }   // the last guest standing halts the process
}

void pause_main_guest(CPUContext* c) {
    static fab::kern::KThread sp_main{};
    sp_main.id        = 1;
    sp_main.priority  = 0x30;
    sp_main.processor = 0;
    sp_main.ctx       = *c;
    fab::kern::Scheduler::get().adopt_current(&sp_main);

    // secondary guest thread #0 -> arg 0, stack top 0x00106000
    c->r[0] = 0x30u;          // priority
    c->r[1] = kPauseEntry;     // entry
    c->r[2] = 0u;             // arg
    c->r[3] = 0x00106000u;    // stack top
    c->r[4] = 0u;             // processor
    svc_dispatch(c, 0x08, kPauseMainPc);

    // secondary guest thread #1 -> arg 1, stack top 0x00105800
    c->r[0] = 0x30u;
    c->r[1] = kPauseEntry;
    c->r[2] = 1u;
    c->r[3] = 0x00105800u;
    c->r[4] = 0u;
    svc_dispatch(c, 0x08, kPauseMainPc);

    // main guest: one-shot event that is never signalled -> block forever,
    // so only the two secondary threads make progress.
    c->r[1] = 0u;
    svc_dispatch(c, 0x17, kPauseMainPc);
    const uint32_t he = c->r[1];
    while (true) {
        c->r[0] = he;
        c->r[2] = 0xFFFFFFFFu;   // low timeout word
        c->r[3] = 0xFFFFFFFFu;   // high timeout word -> infinite wait
        svc_dispatch(c, 0x24, kPauseMainPc);
    }
}

GuestFunc resolve_pause_spin(uint32_t addr) {
    return (addr == kPauseEntry) ? &pause_spin_guest : nullptr;
}

} // namespace

TEST_CASE("pause stops every guest thread, including secondary threads that run independently of the main thread") {
    fab::mem_init();
    if (!fab::mem_is_mapped(0x1FF82000u)) { fab::mem_map(0x1FF82000u, 0x1000u, true); }
    if (!fab::mem_is_mapped(0x00106000u - 0x1000u)) { fab::mem_map(0x00106000u - 0x1000u, 0x1000u, true); }
    fab::kern::reset_objects_for_tests();
    fab::kern::reset_memory_for_tests();
    fab::kern::reset_svc_for_tests();
    fab::kern::Scheduler::get().reset_for_tests();
    fab::kern::set_entry_resolver(&resolve_pause_spin);

    g_pause_n[0].store(0);
    g_pause_n[1].store(0);
    g_pause_stop.store(false);

    CPUContext ctx{};
    ctx.tls = 0x1FF82000u;
    fab::GuestRunner runner;
    runner.start(ctx, &pause_main_guest);

    // both secondary threads share a single CPU slot: only the combined count matters
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(g_pause_n[0].load() + g_pause_n[1].load() > 0);

    runner.pause();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));   // let any thread reach its safe point
    const int frozen = g_pause_n[0].load() + g_pause_n[1].load();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(g_pause_n[0].load() + g_pause_n[1].load() - frozen <= 1);

    runner.resume();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(g_pause_n[0].load() + g_pause_n[1].load() > frozen + 1);

    // thread #0 halts the whole process once it observes the stop flag
    g_pause_stop.store(true);
    for (int i = 0; i < 2000 && runner.status().state == fab::GuestState::Running; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(runner.status().state == fab::GuestState::Halted);
}

#include "game/guest.hpp"

TEST_CASE("current guest context is the adopted kernel thread's CPU context, otherwise the fallback") {
    // Earlier tests may leave the scheduler token with a blocked thread; start from a clean scheduler.
    fab::kern::Scheduler::get().reset_for_tests();
    CPUContext fallback{};
    CHECK(fab::current_guest_ctx(&fallback) == &fallback);   // main test thread is not adopted

    bool ok = false;
    std::thread t([&ok, &fallback] {
        fab::kern::KThread kt{};
        kt.id = 2;
        kt.priority = 0x30;
        kt.processor = 0;
        fab::kern::Scheduler::get().adopt_current(&kt);
        ok = (fab::current_guest_ctx(&fallback) == &kt.ctx);
    });
    t.join();

    CHECK(ok);
}

namespace {

const uint32_t kSpinEntry = 0x00104500u;
const uint32_t kSpinFaultEntry = 0x00104600u;
const uint32_t kSpinMainPc = 0x00104700u;

std::atomic<int> g_spins{0};

void spin_guest(CPUContext* c) {
    for (;;) {
        g_spins.fetch_add(1);
        c->r[0] = 0u;
        c->r[1] = 0u;
        svc_dispatch(c, 0x0A, kSpinEntry);
    }
}

void spin_fault_guest(CPUContext* c) {
    svc_dispatch(c, 0x7F, kSpinFaultEntry);
}

GuestFunc resolve_spin(uint32_t addr) {
    if (addr == kSpinEntry) return &spin_guest;
    if (addr == kSpinFaultEntry) return &spin_fault_guest;
    return nullptr;
}

void spin_main_guest(CPUContext* c) {
    // Fresh per run: a KThread from an earlier round may still be referenced by its blocked host thread.
    auto* kt = new fab::kern::KThread{};
    kt->id = 1;
    kt->priority = 0x30;
    kt->processor = 0;
    kt->ctx = *c;
    fab::kern::Scheduler::get().adopt_current(kt);

    c->r[0] = 0x30;
    c->r[1] = kSpinEntry;
    c->r[2] = 0;
    c->r[3] = 0x00107000u;
    c->r[4] = 0;
    svc_dispatch(c, 0x08, kSpinMainPc);

    c->r[0] = 0x30;
    c->r[1] = kSpinFaultEntry;
    c->r[2] = 0;
    c->r[3] = 0x00108000u;
    c->r[4] = 0;
    svc_dispatch(c, 0x08, kSpinMainPc);

    c->r[1] = 0;
    svc_dispatch(c, 0x17, kSpinMainPc);
    const uint32_t handle = c->r[1];

    c->r[0] = handle;
    c->r[2] = 50000000u;
    c->r[3] = 0u;
    svc_dispatch(c, 0x24, kSpinMainPc);
}

} // namespace

TEST_CASE("secondary fault stops the run with exit 4 and parks the spinning thread") {
    fab::mem_init();
    (void)fab::mem_map(0x1FF82000u, 0x1000u, true);
    (void)fab::mem_map(0x00107000u - 0x1000u, 0x1000u, true);
    (void)fab::mem_map(0x00108000u - 0x1000u, 0x1000u, true);

    fab::kern::reset_objects_for_tests();
    fab::kern::reset_memory_for_tests();
    fab::kern::reset_svc_for_tests();
    fab::kern::Scheduler::get().reset_for_tests();
    fab::kern::set_entry_resolver(&resolve_spin);

    // One run per process: the stop sink and scheduler are process-wide, so repeat runs are
    // checked by running the test binary several times (see the fix-round report).
    for (int round = 0; round < 1; ++round) {
        CPUContext ctx{};
        ctx.tls = 0x1FF82000u;

        fab::GuestRunner runner;
        runner.start(ctx, &spin_main_guest);

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (runner.status().state == fab::GuestState::Running &&
               std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }

        CHECK(runner.status().state == fab::GuestState::Faulted);
        CHECK(runner.status().exit_code == 4);

        const int before = g_spins.load();
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        CHECK(g_spins.load() - before <= 1);
    }
    // Let the blocked guest threads time out and exit before the next test.
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
}

namespace {

const uint32_t kBlockEntry = 0x00104800u;

std::atomic<uint32_t> g_block_handle{0};

void block_main_guest(CPUContext* c) {
    fab::kern::KThread* kt = new fab::kern::KThread{};
    kt->id = 1;
    kt->priority = 0x30;
    kt->processor = 0;
    kt->ctx = *c;

    fab::kern::Scheduler::get().adopt_current(kt);

    // CreateEvent (svc 0x17): r1 = 0, handle returned in c->r[1]
    c->r[1] = 0u;
    svc_dispatch(c, 0x17u, kBlockEntry);
    g_block_handle.store(c->r[1]);

    // WaitSynchronization1 (svc 0x24): r0 = handle, r2/r3 = infinite timeout
    c->r[0] = g_block_handle.load();
    c->r[2] = 0xFFFFFFFFu;
    c->r[3] = 0xFFFFFFFFu;
    svc_dispatch(c, 0x24u, kBlockEntry);
}

GuestFunc resolve_block(uint32_t addr) {
    (void)addr;
    return nullptr;
}

} // namespace

TEST_CASE("window close stop reports exit 0 and the runner ends without hanging") {
    fab::mem_init();
    if (!fab::mem_is_mapped(0x1FF82000u)) {
        (void)fab::mem_map(0x1FF82000u, 0x1000u, true);
    }

    fab::kern::reset_objects_for_tests();
    fab::kern::reset_memory_for_tests();
    fab::kern::reset_svc_for_tests();
    fab::kern::Scheduler::get().reset_for_tests();

    fab::kern::set_entry_resolver(&resolve_block);

    CPUContext ctx{};
    ctx.tls = 0x1FF82000u;

    g_block_handle.store(0u);

    {
        fab::GuestRunner runner;
        runner.start(ctx, &block_main_guest);

        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (g_block_handle.load() == 0u && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }

        CHECK(g_block_handle.load() != 0u);

        fab::kern::report_process_stop(FAB_STOP_HALTED, 0, "window closed");

        deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (runner.status().state == fab::GuestState::Running &&
               std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }

        CHECK(runner.status().state == fab::GuestState::Halted);
        CHECK(runner.status().exit_code == 0);
        CHECK(runner.status().message == "window closed");

        auto ev = std::dynamic_pointer_cast<fab::kern::KEvent>(
            fab::kern::process_handle_table().get(g_block_handle.load()));
        CHECK(ev != nullptr);
        if (ev) {
            fab::kern::Scheduler::get().with_kernel_lock([ev] { ev->set(); });
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(300));
    }
}
