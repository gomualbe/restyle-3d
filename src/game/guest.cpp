#include "game/guest.hpp"

#include <csetjmp>
#include <cstdio>

#include "fabstyle/guest_control.h"

namespace fab {

namespace {
std::atomic<GuestRunner*> g_active{nullptr};
}  // namespace

GuestRunner::~GuestRunner() {
    resume();
    join();
}

void GuestRunner::start(CPUContext& ctx, GuestFunc entry) {
    join();
    {
        std::lock_guard<std::mutex> lk(mu_);
        status_ = GuestStatus{};
    }
    thread_ = std::thread([this, &ctx, entry] { run(&ctx, entry); });
}

void GuestRunner::join() {
    if (thread_.joinable()) thread_.join();
}

GuestStatus GuestRunner::status() const {
    std::lock_guard<std::mutex> lk(mu_);
    return status_;
}

void GuestRunner::set_status(GuestState state, int exit_code, const char* msg) {
    std::lock_guard<std::mutex> lk(mu_);
    status_.state = state;
    status_.exit_code = exit_code;
    status_.message = msg ? msg : "";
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
    auto* self = static_cast<GuestRunner*>(user);
    self->set_status(kind == FAB_STOP_HALTED ? GuestState::Halted : GuestState::Faulted,
                     exit_code, msg);
}

void GuestRunner::on_safe_point() {
    if (GuestRunner* r = g_active.load(std::memory_order_acquire)) r->wait_while_paused();
}

// Guest thread body. Only the setjmp frame lives here; fab_guest_stop longjmps back to it.
void GuestRunner::run(CPUContext* ctx, GuestFunc entry) {
    std::jmp_buf jb;
    if (setjmp(jb) == 0) {
        g_active.store(this, std::memory_order_release);
        fab_set_safe_point_hook(&GuestRunner::on_safe_point);
        fab_stop_arm(&jb, &GuestRunner::on_stop, this);
        entry(ctx);
        set_status(GuestState::Halted, 0, "guest returned to host");
    }
    fab_stop_disarm();
    fab_set_safe_point_hook(nullptr);
    g_active.store(nullptr, std::memory_order_release);
}

}  // namespace fab
