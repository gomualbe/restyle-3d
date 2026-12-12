// FABSTYLE_RUNTIME_KERNEL_SVC_HPP -- supervisor-call dispatch interface for the runtime kernel.
#ifndef FABSTYLE_RUNTIME_KERNEL_SVC_HPP
#define FABSTYLE_RUNTIME_KERNEL_SVC_HPP

#include <cstdint>
#include <functional>
#include <string>

#include "fabstyle/cpu_context.h"
#include "fabstyle/dispatch.h"

namespace fab {
namespace kern {

// When true, every supervisor call is traced to the active log sink.
extern bool g_trace_svc;

// Receives one formatted line per service event.
using LogSink = std::function<void(const std::string&)>;

// Installs a log sink; an empty sink restores writing lines to stderr.
void set_log_sink(LogSink sink);

// Maps a guest address to its entry point; a null resolver unsets the mapping.
void set_entry_resolver(GuestFunc (*resolver)(uint32_t addr));

// Installs the sink invoked when a process is stopped (kind, exit_code, msg).
using ProcessStopSink = void (*)(int kind, int exit_code, const char* msg);

// Sets or clears the process-stop sink; pass nullptr to remove it.
void set_process_stop_sink(ProcessStopSink sink);

// Reports a process stop through the installed sink; prints and exits when none is set.
void report_process_stop(int kind, int exit_code, const char* msg);

// True once a process stop has been reported; guest threads park at their next safe point.
bool stop_requested();

// Forgets a previous stop (called when a new run starts).
void clear_stop();

// Blocks the calling host thread forever (used by a guest thread after a stop).
[[noreturn]] void park_forever();

// Hook called on wait/wake transitions with the thread id, pc and handle list.
using WaitWakeHook = void (*)(uint32_t thread_id, uint32_t pc, const uint32_t* handles, int32_t count, int32_t index);

// Sets or clears the wait/wake hook; pass nullptr to remove it.
void set_wait_wake_hook(WaitWakeHook hook);

// Connects to a named IPC port and stores the session handle in *out_handle.
using IpcConnectHook = uint32_t (*)(const std::string& port_name, uint32_t* out_handle);

// Services one pending request on an IPC session.
using IpcRequestHook = uint32_t (*)(uint32_t session_handle);

// Installs the IPC hooks; nullptr for either argument unsets that hook.
void set_ipc_hooks(IpcConnectHook connect, IpcRequestHook request);

// Current 3DS system tick (268111856 Hz) from a process-wide epoch; shared by GetSystemTick and the shared page.
uint64_t system_tick_now();

// PC of the supervisor call being dispatched on the calling host thread.
uint32_t current_svc_pc();

// Writes one line through the active log sink (stderr when none is set).
void log_svc_line(const std::string& line);

// Clears all hooks, the resolver, the log sink and the thread counter.
void reset_svc_for_tests();

}  // namespace kern
}  // namespace fab

// Dispatches one supervisor call: ctx is the guest state, imm the encoded service id, pc the faulting address.
extern "C" void svc_dispatch(CPUContext* ctx, uint32_t imm, uint32_t pc);

#endif  // FABSTYLE_RUNTIME_KERNEL_SVC_HPP
