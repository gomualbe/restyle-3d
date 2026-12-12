#include "game/guest.hpp"

#include <csetjmp>
#include <cstdio>

#include <atomic>
#include <condition_variable>
#include <mutex>

#include "fabstyle/guest_control.h"
#include "runtime/kernel/scheduler.hpp"
#include "runtime/kernel/svc.hpp"

namespace fab {

namespace {
std::atomic<GuestRunner*> g_active{nullptr};
std::atomic<GuestRunner*> g_owner{nullptr};
}  // namespace

GuestRunner::~GuestRunner() {
    GuestRunner* self = this;
    g_owner.compare_exchange_strong(self, nullptr, std::memory_order_acq_rel);

    GuestRunner* self2 = this;
    g_active.compare_exchange_strong(self2, nullptr, std::memory_order_acq_rel);

    resume();
    join();
}

void GuestRunner::start(CPUContext& ctx, GuestFunc entry) {
    join();
    {
        std::lock_guard<std::mutex> lk(mu_);
        status_ = GuestStatus{};
    }
    fab::kern::clear_stop();
    fab::kern::set_process_stop_sink(&GuestRunner::on_process_stop);
    g_owner.store(this, std::memory_order_release);
    g_active.store(this, std::memory_order_release);
    fab_set_safe_point_hook(&GuestRunner::on_safe_point);
    thread_ = std::thread([this, &ctx, entry] { run(&ctx, entry); });
}

// Waits until a stop is recorded, then detaches the main guest thread: after a stop raised on
// another guest thread it may stay blocked in the kernel, so it cannot be joined.
void GuestRunner::join() {
    if (!thread_.joinable()) return;
    {
        std::unique_lock<std::mutex> lk(mu_);
        cv_.wait(lk, [this] { return status_.state != GuestState::Running; });
    }
    thread_.detach();
}

GuestStatus GuestRunner::status() const {
    std::lock_guard<std::mutex> lk(mu_);
    return status_;
}

// Only the first stop is recorded: a later stop from another guest thread does not overwrite it.
void GuestRunner::set_status(GuestState state, int exit_code, const char* msg) {
    std::lock_guard<std::mutex> lk(mu_);
    if (status_.state != GuestState::Running) return;
    status_.state = state;
    status_.exit_code = exit_code;
    status_.message = msg ? msg : "";
    cv_.notify_all();
}

void GuestRunner::on_process_stop(int kind, int exit_code, const char* msg) {
    if (GuestRunner* r = g_owner.load(std::memory_order_acquire)) {
        r->set_status(kind == FAB_STOP_HALTED ? GuestState::Halted : GuestState::Faulted,
                      exit_code, msg);
    }
}

void GuestRunner::pause() {
    paused_.store(true, std::memory_order_release);
}

void GuestRunner::resume() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        paused_.store(false, std::memory_order_release);
    }
    cv_.notify_all();
}

bool GuestRunner::paused() const {
    return paused_.load(std::memory_order_acquire);
}

void GuestRunner::wait_while_paused() {
    if (!paused_.load(std::memory_order_acquire)) return;
    std::unique_lock<std::mutex> lk(mu_);
    cv_.wait(lk, [this] { return !paused_.load(std::memory_order_acquire); });
}

void GuestRunner::on_stop(int kind, int exit_code, const char* msg, void* user) {
    (void)user;
    fab::kern::report_process_stop(kind, exit_code, msg);
}

void GuestRunner::on_safe_point() {
    if (GuestRunner* r = g_active.load(std::memory_order_acquire)) r->wait_while_paused();
}

// Guest thread body. Only the setjmp frame lives here; fab_guest_stop longjmps back to it.
void GuestRunner::run(CPUContext* ctx, GuestFunc entry) {
    std::jmp_buf jb;
    if (setjmp(jb) == 0) {
        fab_stop_arm(&jb, &GuestRunner::on_stop, this);
        entry(ctx);
        set_status(GuestState::Halted, 0, "guest returned to host");
    }
    // g_active is registered in start() and cleared only by ~GuestRunner: a detached thread that
    // exits late must not touch a registration made by a newer runner (same address reuse).
    fab_stop_disarm();
}

CPUContext* current_guest_ctx(CPUContext* fallback) {
    CPUContext* c = fab_current_ctx();
    return c != nullptr ? c : fallback;
}

}  // namespace fab
