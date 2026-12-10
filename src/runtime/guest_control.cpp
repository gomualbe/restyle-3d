#include <windows.h>
#include <csetjmp>
#include <cstdio>
#include <cstdlib>
#include "fabstyle/guest_control.h"
#include "runtime/guest_control.hpp"

namespace {

struct StopTarget {
    void* jmp = nullptr;          // jmp_buf* of the armed setjmp; nullptr = not armed
    FabStopHook hook = nullptr;
    void* user = nullptr;
    DWORD tid = 0;                // guest thread that armed the target
};

StopTarget g_arm;
char g_fault_copy[512];           // message copy for the fault path

bool armed_here() {
    return g_arm.jmp != nullptr && GetCurrentThreadId() == g_arm.tid;
}

[[noreturn]] void jump_back() {
    std::longjmp(*static_cast<std::jmp_buf*>(g_arm.jmp), 1);
}

}  // namespace

extern "C" void (*fab_safe_point_hook)(void) = nullptr;

extern "C" void fab_stop_arm(void* jmp, FabStopHook hook, void* user) {
    g_arm.jmp = jmp;
    g_arm.hook = hook;
    g_arm.user = user;
    g_arm.tid = GetCurrentThreadId();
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
    g_arm.hook(kind, msg, g_arm.user);
    jump_back();
}

extern "C" void fab_safe_point(void) {
    if (fab_safe_point_hook) fab_safe_point_hook();
}

extern "C" void fab_set_safe_point_hook(void (*hook)(void)) {
    fab_safe_point_hook = hook;
}

namespace fab {

// Longjmp from inside the vectored handler: the unwinder walks the exception dispatcher frames
// (valid unwind info) and the faulting guest frames, then resumes at the armed setjmp. A redirect
// into a trampoline without a return address was tried and crashed in the unwinder.
void stop_from_exception(const char* msg) {
    if (!armed_here()) return;
    std::snprintf(g_fault_copy, sizeof g_fault_copy, "%s", msg ? msg : "GUEST FAULT");
    g_arm.hook(FAB_STOP_FAULTED, g_fault_copy, g_arm.user);
    jump_back();
}

}  // namespace fab
