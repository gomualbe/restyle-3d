#include "game/frame_loop.hpp"

#include <chrono>
#include <cstdio>
#include <mutex>
#include <thread>
#include <utility>

#include "fabstyle/guest_control.h"
#include "hle/gsp.hpp"
#include "hle/hid.hpp"
#include "runtime/kernel/svc.hpp"

namespace fab {

FrameLoop::FrameLoop(uint32_t frames, IsGspEvent is_gsp_event)
    : target_(frames), is_gsp_event_(std::move(is_gsp_event)) {}

void FrameLoop::on_wait_wake(uint32_t thread_id, uint32_t pc, const uint32_t* handles, int32_t count, int32_t index) {
    std::lock_guard<std::mutex> lk(mu_);
    if (reached_) return;

    if (index < 0 || index >= count || !is_gsp_event_ || !is_gsp_event_(handles[index])) return;

    if (count_ != 0 && thread_ != thread_id) count_ = 0;

    thread_ = thread_id;
    ++count_;

    if (count_ < target_) return;

    reached_ = true;
    char buf[128];
    std::snprintf(buf, sizeof buf, "M2: frame loop reached (%u vblank waits) thread=%u pc=0x%08X", target_, thread_id, pc);
    fab::kern::report_process_stop(FAB_STOP_HALTED, 0, buf);
}

void FrameLoop::on_unimpl() {
    std::lock_guard<std::mutex> lk(mu_);
    count_ = 0;
}

bool FrameLoop::reached() const {
    std::lock_guard<std::mutex> lk(mu_);
    return reached_;
}

uint32_t FrameLoop::count() const {
    std::lock_guard<std::mutex> lk(mu_);
    return count_;
}

namespace {

FrameLoop* g_loop = nullptr;

void wait_trampoline(uint32_t thread_id, uint32_t pc, const uint32_t* handles, int32_t count, int32_t index) {
    if (g_loop != nullptr) {
        g_loop->on_wait_wake(thread_id, pc, handles, count, index);
    }
}

}  // namespace

void install_frame_loop(FrameLoop* loop) {
    g_loop = loop;
    kern::set_wait_wake_hook(loop != nullptr ? &wait_trampoline : nullptr);
}

void vblank_loop(const std::atomic<bool>& quit) {
    const auto period = std::chrono::nanoseconds(static_cast<int64_t>(1000000000.0 / 59.83));
    auto next = std::chrono::steady_clock::now();

    while (!quit.load(std::memory_order_acquire)) {
        next += period;
        std::this_thread::sleep_until(next);
        if (quit.load(std::memory_order_acquire)) break;
        fab::hle::gsp_vblank();
        fab::hle::hid_update(fab::kern::system_tick_now());
    }
}

}  // namespace fab
