/* Guest control: how generated/interpreted guest code ends (halt, fault) and how the host
 * pauses it at safe points. Implemented in the runtime; the game shell installs the hooks.
 *
 * Longjmp note: generated code and the dispatch path hold no C++ objects with destructors
 * between the jmp_buf setjmp and fab_guest_stop / the fault trampoline. On clang-cl the longjmp
 * performs SEH unwinding, which is acceptable because no such frames exist. On mingw longjmp runs
 * no destructors at all, so the same invariant is what keeps this path safe there. */
#ifndef FABSTYLE_GUEST_CONTROL_H
#define FABSTYLE_GUEST_CONTROL_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { FAB_STOP_HALTED = 0, FAB_STOP_FAULTED = 1 };

/* Called on the guest thread with the kind, the exit code the caller asked for (4 unimplemented or
 * thumb, 5 guest fault, 0 halt) and the message. Must not longjmp or throw. */
typedef void (*FabStopHook)(int kind, int exit_code, const char* msg, void* user);

/* Arms the stop path for the calling thread. jmp is a jmp_buf* that was set by setjmp on this
 * same thread and is still live. Disarm before that frame returns. */
void fab_stop_arm(void* jmp, FabStopHook hook, void* user);
void fab_stop_disarm(void);

/* Ends guest execution. Without an armed target on this thread the message is printed
 * (halt: stdout, fault: stderr) and the process exits with exit_code. With a target the hook runs
 * and control longjmps back to the armed setjmp. Never returns. */
void fab_guest_stop(int kind, int exit_code, const char* msg);

/* Safe point: the guest calls this at svc and indirect-dispatch entry. The hook (installed by
 * the host) may block while the guest is paused. It is process-wide: every guest thread runs it.
 * Defaults to no-op when no hook is set. */
void fab_safe_point(void);
void fab_set_safe_point_hook(void (*hook)(void));

#ifdef __cplusplus
}
#endif
#endif
