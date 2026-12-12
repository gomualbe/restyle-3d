#include <csetjmp>
#include <cstdio>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <thread>
#include "fabstyle/guest_control.h"
#include "runtime/guest_control.hpp"
#include "runtime/kernel/scheduler.hpp"
#include "runtime/kernel/svc.hpp"

namespace {

struct StopTarget {
    void* jmp = nullptr;          // jmp_buf* of the armed setjmp; nullptr = not armed
    FabStopHook hook = nullptr;
    void* user = nullptr;
};

// Per-thread: only the guest thread arms, reads and uses its own target.
thread_local StopTarget g_arm;
char g_fault_copy[512];           // message copy for the fault path

bool armed_here() {
    return g_arm.jmp != nullptr;
}

[[noreturn]] void jump_back() {
    std::longjmp(*static_cast<std::jmp_buf*>(g_arm.jmp), 1);
}

}  // namespace

namespace {
std::atomic<void (*)(void)> g_safe_point_hook{nullptr};
}  // namespace

extern "C" void fab_stop_arm(void* jmp, FabStopHook hook, void* user) {
    g_arm.jmp = jmp;
    g_arm.hook = hook;
    g_arm.user = user;
}

extern "C" void fab_stop_disarm(void) {
    g_arm = StopTarget{};
}

extern "C" void fab_guest_stop(int kind, int exit_code, const char* msg) {
    if (!armed_here()) {
        FILE* out = (kind == FAB_STOP_HALTED) ? stdout : stderr;
        std::fputs(msg ? msg : "", out);
        std::fputc('\n', out);
        std::fflush(out);
        std::exit(exit_code);
    }
    if (kind == FAB_STOP_FAULTED) {
        std::fputs(msg ? msg : "", stderr);
        std::fputc('\n', stderr);
        std::fflush(stderr);
    }
    g_arm.hook(kind, exit_code, msg, g_arm.user);
    jump_back();
}

extern "C" void fab_safe_point(void) {
    if (auto hook = g_safe_point_hook.load(std::memory_order_acquire)) hook();
    fab::kern::Scheduler::get().safe_point();

    if (fab::kern::stop_requested()) fab::kern::park_forever();
}

extern "C" void fab_set_safe_point_hook(void (*hook)(void)) {
    g_safe_point_hook.store(hook, std::memory_order_release);
}

namespace fab {

// Longjmp from inside the vectored handler: the unwinder walks the exception dispatcher frames
// (valid unwind info) and the faulting guest frames, then resumes at the armed setjmp. A redirect
// into a trampoline without a return address was tried and crashed in the unwinder.
void stop_from_exception(int exit_code, const char* msg) {
    if (!armed_here()) return;
    std::snprintf(g_fault_copy, sizeof g_fault_copy, "%s", msg ? msg : "GUEST FAULT");
    g_arm.hook(FAB_STOP_FAULTED, exit_code, g_fault_copy, g_arm.user);
    jump_back();
}

}  // namespace fab

namespace fab::kern {

namespace {
ProcessStopSink g_stop_sink = nullptr;
}  // namespace

namespace {
std::atomic<bool> g_stop_requested{false};
}  // namespace

bool stop_requested() { return g_stop_requested.load(std::memory_order_acquire); }

void clear_stop() { g_stop_requested.store(false, std::memory_order_release); }

[[noreturn]] void park_forever() {
    // Release the scheduler's CPU slot first, otherwise no other guest thread can run.
    Scheduler::get().exit_current();
    for (;;) {
        std::this_thread::sleep_for(std::chrono::hours(24));
    }
}

// The first stop of a run wins; later stops are ignored. The sink records the status.
void report_process_stop(int kind, int exit_code, const char* msg) {
    if (g_stop_requested.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

    if (g_stop_sink != nullptr) {
        g_stop_sink(kind, exit_code, msg);
        return;
    }

    if (kind == FAB_STOP_HALTED) {
        std::printf("%s\n", msg ? msg : "");
    } else {
        std::fprintf(stderr, "%s\n", msg ? msg : "");
    }
    std::fflush(stdout);
    std::fflush(stderr);
    std::exit(exit_code);
}

void set_process_stop_sink(ProcessStopSink sink) { g_stop_sink = sink; }

}  // namespace fab::kern
