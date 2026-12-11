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
