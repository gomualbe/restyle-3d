#include "runtime/kernel/svc.hpp"

#include <chrono>
#include <csetjmp>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "fabstyle/guest_control.h"
#include "fabstyle/mem.h"
#include "runtime/kernel/handles.hpp"
#include "runtime/kernel/kthread.hpp"
#include "runtime/kernel/memory_mgr.hpp"
#include "runtime/kernel/objects.hpp"
#include "runtime/kernel/scheduler.hpp"
#include "runtime/memory.hpp"

namespace fab::kern {

bool g_trace_svc = false;

namespace {

LogSink g_sink;

GuestFunc (*g_resolver)(uint32_t) = nullptr;

WaitWakeHook g_wait_hook = nullptr;

IpcConnectHook g_connect = nullptr;
IpcRequestHook g_request = nullptr;

// TLS slot allocator: index 0 is reserved for the main thread.
uint32_t g_next_tls_index = 1;

constexpr uint32_t kTlsBase   = 0x1FF82000u;
constexpr uint32_t kTlsStride = 0x200u;
constexpr uint32_t kTlsSlots  = 8u;

// Stop exit code marking a normal thread exit.
constexpr uint32_t kThreadExitCode = 0x7Eu;

// Return address for interpreted thread bodies.
constexpr uint32_t kSentinelPc = 0xFFFF0000u;

constexpr uint32_t kProcessId = 1u;

constexpr uint32_t kErrInvalidHandle = 0xD8E007F7u;
constexpr uint32_t kErrOutOfRange    = 0xD8E007FDu;
constexpr uint32_t kErrInvalidEnum   = 0xD8E007EDu;

void log_line(const std::string& line) {
    if (g_sink) {
        g_sink(line);
        return;
    }
    std::fputs(line.c_str(), stderr);
    std::fputc('\n', stderr);
}

[[noreturn]] void unimpl_svc(uint32_t imm, uint32_t pc) {
    char buf[80];
    std::snprintf(buf, sizeof(buf), "UNIMPL SVC 0x%02X at 0x%08X", imm, pc);
    fab_guest_stop(FAB_STOP_FAULTED, 4, buf);
    std::abort();  // unreachable fallback
}

const char* svc_name(uint32_t imm) {
    switch (imm) {
        case 0x01: return "ControlMemory";
        case 0x02: return "QueryMemory";
        case 0x03: return "ExitProcess";
        case 0x08: return "CreateThread";
        case 0x09: return "ExitThread";
        case 0x0A: return "SleepThread";
        case 0x13: return "CreateMutex";
        case 0x14: return "ReleaseMutex";
        case 0x15: return "CreateSemaphore";
        case 0x16: return "ReleaseSemaphore";
        case 0x17: return "CreateEvent";
        case 0x18: return "SignalEvent";
        case 0x19: return "ClearEvent";
        case 0x1A: return "CreateTimer";
        case 0x1B: return "SetTimer";
        case 0x1C: return "CancelTimer";
        case 0x1D: return "ClearTimer";
        case 0x1E: return "CreateMemoryBlock";
        case 0x1F: return "MapMemoryBlock";
        case 0x20: return "UnmapMemoryBlock";
        case 0x21: return "CreateAddressArbiter";
        case 0x22: return "ArbitrateAddress";
        case 0x23: return "CloseHandle";
        case 0x24: return "WaitSynchronization1";
        case 0x25: return "WaitSynchronizationN";
        case 0x27: return "DuplicateHandle";
        case 0x28: return "GetSystemTick";
        case 0x2D: return "ConnectToPort";
        case 0x32: return "SendSyncRequest";
        case 0x35: return "GetProcessId";
        case 0x38: return "GetResourceLimit";
        case 0x3A: return "GetResourceLimitCurrentValues";
        case 0x3C: return "Break";
        case 0x3D: return "OutputDebugString";
        default:   return "Unknown";
    }
}

std::string read_guest_string(uint32_t addr, uint32_t max_len) {
    std::string out;
    if (max_len == 0u) return out;
    out.reserve(max_len);
    for (uint32_t i = 0; i < max_len; ++i) {
        const unsigned char c = static_cast<unsigned char>(MEM_READ8(addr + i));
        if (c == '\0') break;
        out.push_back(static_cast<char>(c));
    }
    return out;
}

}  // namespace

void set_log_sink(LogSink sink) { g_sink = std::move(sink); }

void set_entry_resolver(GuestFunc (*resolver)(uint32_t addr)) {
    g_resolver = resolver;
}

void set_ipc_hooks(IpcConnectHook connect, IpcRequestHook request) {
    g_connect = std::move(connect);
    g_request = std::move(request);
}

thread_local uint32_t g_svc_pc = 0;

uint32_t current_svc_pc() { return g_svc_pc; }

void log_svc_line(const std::string& line) { log_line(line); }

namespace {
// Routes the scheduler's event lines to the SVC log sink once this unit is linked.
const bool g_sched_log_installed = (set_scheduler_log(&log_svc_line), true);
}  // namespace

namespace {

void thread_stop_hook(int kind, int exit_code, const char* msg, void* user) {
    (void)user;

    // Normal thread termination: kThreadExitCode halts are expected and must
    // not tear down the runtime -- the setjmp frame installed in thread_main
    // resumes execution there.
    if (kind == FAB_STOP_HALTED && exit_code == static_cast<int>(kThreadExitCode)) {
        return;
    }

    // With a process-stop sink (installed by the game runner) this returns and
    // fab_guest_stop longjmps back to thread_main's setjmp; without one the
    // process ends here, as before.
    fab::kern::report_process_stop(kind, exit_code, msg);
}


}  // namespace

namespace {




void svc_sleep_thread(CPUContext* c) {
    uint64_t ns = (static_cast<uint64_t>(c->r[1]) << 32) | c->r[0];

    if (ns == 0) {
        Scheduler::get().yield();
        c->r[0] = 0;
        return;
    }

    auto ev = std::make_shared<KEvent>(ResetType::OneShot);
    uint32_t h = process_handle_table().add(ev);

    int32_t idx = -1;
    // The wait is expected to time out; the result is intentionally ignored.
    (void)wait_sync_n(&h, 1, false, static_cast<int64_t>(ns), &idx);

    process_handle_table().close(h);
    c->r[0] = 0;
}

}  // namespace

namespace {

void svc_exit_thread(CPUContext* c) {
    (void)c;  // No register or memory side effects: the guest is simply halted here.
    fab_guest_stop(FAB_STOP_HALTED, static_cast<int>(kThreadExitCode), "thread exit");
}

void svc_exit_process(CPUContext* c) {
    (void)c;
    fab_guest_stop(FAB_STOP_HALTED, 0, "ExitProcess");
}


void svc_release_mutex(CPUContext* c) {
    auto obj = process_handle_table().get(c->r[0]);
    KMutex* m = dynamic_cast<KMutex*>(obj.get());
    if (m == nullptr) {
        c->r[0] = kErrInvalidHandle;
        return;
    }
    KThread* cur = Scheduler::get().current();
    uint32_t result = 0;
    Scheduler::get().with_kernel_lock([&] { result = m->release(cur); });
    c->r[0] = result;
}




}  // namespace

namespace {

// SVC 0x18 SignalEvent: r0 = handle
void svc_signal_event(CPUContext* c) {
    auto obj = process_handle_table().get(c->r[0]);
    KEvent* ev = dynamic_cast<KEvent*>(obj.get());
    if (ev == nullptr) {
        c->r[0] = kErrInvalidHandle;
        return;
    }
    signal_and_yield([ev] { ev->set(); });
    c->r[0] = 0;
}

// SVC 0x19 ClearEvent: r0 = handle
void svc_clear_event(CPUContext* c) {
    auto obj = process_handle_table().get(c->r[0]);
    KEvent* ev = dynamic_cast<KEvent*>(obj.get());
    if (ev == nullptr) {
        c->r[0] = kErrInvalidHandle;
        return;
    }
    Scheduler::get().with_kernel_lock([ev] { ev->clear(); });
    c->r[0] = 0;
}



// SVC 0x1C: cancel a timer (marks it inactive without firing).
void svc_cancel_timer(CPUContext* c) {
    auto t = std::dynamic_pointer_cast<KTimer>(process_handle_table().get(c->r[0]));
    if (!t) {
        c->r[0] = kErrInvalidHandle;
        return;
    }
    Scheduler::get().with_kernel_lock([t] { timer_cancel_locked(*t); });
    c->r[0] = 0;
}

// SVC 0x1D: clear a timer (cancel + drop pending fire state).
void svc_clear_timer(CPUContext* c) {
    auto t = std::dynamic_pointer_cast<KTimer>(process_handle_table().get(c->r[0]));
    if (!t) {
        c->r[0] = kErrInvalidHandle;
        return;
    }
    Scheduler::get().with_kernel_lock([t] { t->cancel(); });
    c->r[0] = 0;
}




// SVC 0x21 CreateAddressArbiter: no inputs
void svc_create_address_arbiter(CPUContext* c) {
    auto arb = std::make_shared<KAddressArbiter>();
    const uint32_t h = process_handle_table().add(arb);
    c->r[0] = 0;
    c->r[1] = h;
}


}  // namespace

namespace {

// SVC 0x23 CloseHandle: r0 = handle
void svc_close_handle(CPUContext* c) {
    const uint32_t h = c->r[0];
    c->r[0] = process_handle_table().close(h) ? 0u : kErrInvalidHandle;
}






// SVC 0x32 SendSyncRequest: r0 = session handle. Dispatcher guarantees g_request is set.
void svc_send_sync_request(CPUContext* c) {
    c->r[0] = g_request(c->r[0]);
}


// SVC 0x38 GetResourceLimit: r0 = process handle; placeholder limit object
void svc_get_resource_limit(CPUContext* c) {
    auto obj = std::make_shared<KEvent>(ResetType::Sticky);
    uint32_t handle = process_handle_table().add(obj);
    c->r[0] = 0;
    c->r[1] = handle;
}

// SVC 0x3A GetResourceLimitCurrentValues: r0 = s64 values ptr, r3 = count; reports zeros
void svc_get_resource_limit_values(CPUContext* c) {
    const uint32_t addr = c->r[0];
    const uint32_t count = c->r[3];
    for (uint32_t i = 0; i < count; ++i) {
        MEM_WRITE32(addr + 8 * i, 0);
        MEM_WRITE32(addr + 8 * i + 4, 0);
    }
    c->r[0] = 0;
}

// SVC 0x3C Break: r0 = reason
void svc_break(CPUContext* c) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "GUEST BREAK reason=%u", c->r[0]);
    fab_guest_stop(FAB_STOP_FAULTED, 4, buf);
}

// SVC 0x3D OutputDebugString: r0 = text ptr, r1 = length
void svc_output_debug_string(CPUContext* c) {
    uint32_t len = c->r[1] > 4096u ? 4096u : c->r[1];
    std::string text = read_guest_string(c->r[0], len);
    log_line(text);
    c->r[0] = 0;
}

}  // namespace

namespace {

std::mutex g_tls_mu;
std::vector<uint32_t> g_tls_free;

// Returns a free TLS slot index (never 0), or kTlsSlots when none is left.
uint32_t alloc_tls_index() {
    std::lock_guard<std::mutex> lk(g_tls_mu);
    if (!g_tls_free.empty()) {
        uint32_t idx = g_tls_free.back();
        g_tls_free.pop_back();
        return idx;
    }
    if (g_next_tls_index < kTlsSlots) {
        return g_next_tls_index++;
    }
    return kTlsSlots;  // none available
}

// Returns a TLS slot to the pool once its thread has exited; slot 0 is never freed.
void free_tls_index(uint32_t index) {
    if (index == 0u) return;
    std::lock_guard<std::mutex> lk(g_tls_mu);
    g_tls_free.push_back(index);
}

void thread_main(KThread* kt, uint32_t entry, uint32_t arg, uint32_t stack_top,
                 uint32_t tls, uint32_t tls_index) {
  kt->ctx = CPUContext{};
  kt->ctx.r[0] = arg; kt->ctx.r[13] = stack_top; kt->ctx.r[14] = kSentinelPc; kt->ctx.r[15] = entry; kt->ctx.fpscr = 0x03C00000u; kt->ctx.tls = tls;
  std::jmp_buf jb;
  if (setjmp(jb) == 0) {
    fab_stop_arm(&jb, thread_stop_hook, nullptr);
    GuestFunc fn = g_resolver ? g_resolver(entry) : nullptr;
    if (fn != nullptr) { fn(&kt->ctx); } else { dispatch_jump(&kt->ctx, entry, kSentinelPc, stack_top); }
  }
  fab_stop_disarm();
  Scheduler::get().with_kernel_lock([kt, tls_index] {
    thread_object_for(kt)->mark_exited_locked();
    free_tls_index(tls_index);
  });
}

// SVC 0x01 ControlMemory: r0 = op, r1 = addr0, r2 = addr1, r3 = size, r4 = perm. Out: r1 = address.
void svc_control_memory(CPUContext* c) {
    uint32_t out = 0;
    const uint32_t r = control_memory(c->r[0], c->r[1], c->r[2], c->r[3], c->r[4], &out);
    c->r[0] = r;
    c->r[1] = out;
}

// SVC 0x08 CreateThread: r0 = priority, r1 = entry, r2 = arg, r3 = stack top, r4 = processor. Out: r1 = handle.
void svc_create_thread(CPUContext* c) {
    const uint32_t prio = c->r[0];
    if (prio > 0x3F) { c->r[0] = kErrOutOfRange; return; }
    const uint32_t entry     = c->r[1];
    const uint32_t arg       = c->r[2];
    const uint32_t stack_top = c->r[3];
    const int      processor = static_cast<int>(c->r[4]);
    const uint32_t index = alloc_tls_index();
    if (index >= kTlsSlots) { c->r[0] = kErrOutOfRange; return; }
    const uint32_t tls = kTlsBase + kTlsStride * index;
    if (!fab::mem_is_mapped(kTlsBase)) fab::mem_map(kTlsBase, 0x1000u, true);
    KThread* kt = Scheduler::get().spawn(static_cast<int32_t>(prio), processor,
        [entry, arg, stack_top, tls, index](KThread* k) { thread_main(k, entry, arg, stack_top, tls, index); });
    const uint32_t h = process_handle_table().add(thread_object_for(kt));
    c->r[0] = 0; c->r[1] = h;
}

// SVC 0x13 CreateMutex: r1 = initially locked flag. Out: r1 = handle.
void svc_create_mutex(CPUContext* c) {
    auto m = std::make_shared<KMutex>();
    if (c->r[1] != 0) {
        KThread* cur = Scheduler::get().current();
        if (cur != nullptr) {
            Scheduler::get().with_kernel_lock([&m, cur] { m->acquire(cur); });
        }
    }
    const uint32_t h = process_handle_table().add(m);
    c->r[0] = 0;
    c->r[1] = h;
}

// SVC 0x15 CreateSemaphore: r1 = initial count, r2 = maximum count. Out: r1 = handle.
void svc_create_semaphore(CPUContext* c) {
    const int32_t init = static_cast<int32_t>(c->r[1]);
    const int32_t max  = static_cast<int32_t>(c->r[2]);
    if (max <= 0 || init < 0 || init > max) {
        c->r[0] = kErrOutOfRange;
        return;
    }
    auto s = std::make_shared<KSemaphore>(init, max);
    const uint32_t h = process_handle_table().add(s);
    c->r[0] = 0;
    c->r[1] = h;
}

// SVC 0x16 ReleaseSemaphore: r1 = handle, r2 = release count. Out: r1 = previous count.
void svc_release_semaphore(CPUContext* c) {
    auto obj = process_handle_table().get(c->r[1]);
    KSemaphore* s = dynamic_cast<KSemaphore*>(obj.get());
    if (!s) {
        c->r[0] = kErrInvalidHandle;
        return;
    }
    int32_t prev = 0;
    uint32_t result = 0;
    Scheduler::get().with_kernel_lock([&]() {
        result = s->release(static_cast<int32_t>(c->r[2]), &prev);
    });
    c->r[0] = result;
    c->r[1] = static_cast<uint32_t>(prev);
}

// SVC 0x17 CreateEvent: r1 = reset type. Out: r1 = handle.
void svc_create_event(CPUContext* c) {
    if (c->r[1] > 2u) {
        c->r[0] = kErrInvalidEnum;
        return;
    }
    auto ev = std::make_shared<KEvent>(static_cast<ResetType>(c->r[1]));
    const uint32_t h = process_handle_table().add(ev);
    c->r[0] = 0u;
    c->r[1] = h;
}

// SVC 0x1A CreateTimer: r1 = reset type. Out: r1 = handle.
void svc_create_timer(CPUContext* c) {
    if (c->r[1] > 2u) {
        c->r[0] = kErrInvalidEnum;
        return;
    }
    auto t = std::make_shared<KTimer>(static_cast<ResetType>(c->r[1]));
    const uint32_t h = process_handle_table().add(t);
    c->r[0] = 0;
    c->r[1] = h;
}

// SVC 0x1B SetTimer: r0 = handle, r1 = interval low, r2 = initial low, r3 = initial high, r4 = interval high.
void svc_set_timer(CPUContext* c) {
    const int64_t interval = static_cast<int64_t>((uint64_t(c->r[4]) << 32) | uint64_t(c->r[1]));
    const int64_t initial  = static_cast<int64_t>((uint64_t(c->r[3]) << 32) | uint64_t(c->r[2]));
    auto obj = process_handle_table().get(c->r[0]);
    if (!dynamic_cast<KTimer*>(obj.get())) {
        c->r[0] = kErrInvalidHandle;
        return;
    }
    timer_arm(std::static_pointer_cast<KTimer>(obj), initial, interval);
    c->r[0] = 0;
}


// SVC 0x22 ArbitrateAddress: r0 = handle, r1 = address, r2 = type, r3 = value, r4 = timeout low, r5 = timeout high.
void svc_arbitrate_address(CPUContext* c) {
    const int64_t timeout = static_cast<int64_t>(
        (static_cast<uint64_t>(c->r[5]) << 32) | static_cast<uint64_t>(c->r[4]));
    auto obj = process_handle_table().get(c->r[0]);
    KAddressArbiter* arb = dynamic_cast<KAddressArbiter*>(obj.get());
    if (!arb) {
        c->r[0] = kErrInvalidHandle;
        return;
    }
    // arbitrate() may block: no kernel lock held, obj keeps the object alive.
    c->r[0] = arbitrate(*arb, c->r[1], c->r[2], static_cast<int32_t>(c->r[3]), timeout);
}

void notify_wait_wake(const uint32_t* handles, int32_t count, uint32_t result, int32_t index) {
    if (g_wait_hook == nullptr || result != 0u || index < 0 || index >= count) return;
    KThread* cur = Scheduler::get().current();
    const uint32_t tid = cur ? cur->id : 0u;
    g_wait_hook(tid, g_svc_pc, handles, count, index);
}

// SVC 0x24 WaitSynchronization1: r0 = handle, r2 = timeout low, r3 = timeout high.
void svc_wait_sync1(CPUContext* c) {
    uint32_t h = c->r[0];
    const int64_t timeout = static_cast<int64_t>(
        (static_cast<uint64_t>(c->r[3]) << 32) | static_cast<uint64_t>(c->r[2]));
    int32_t idx = -1;
    c->r[0] = wait_sync_n(&h, 1, false, timeout, &idx);
    notify_wait_wake(&h, 1, c->r[0], idx);
}

// SVC 0x25 WaitSynchronizationN: r0 = timeout low, r1 = handles ptr, r2 = count, r3 = wait_all, r4 = timeout high. Out: r1 = index.
void svc_wait_sync_n(CPUContext* c) {
    const uint32_t count = c->r[2];
    if (count > 64u) {
        c->r[0] = kErrOutOfRange;
        return;
    }
    std::vector<uint32_t> hs(count);
    for (uint32_t i = 0; i < count; ++i) hs[i] = MEM_READ32(c->r[1] + 4u * i);
    const int64_t timeout = static_cast<int64_t>(
        (static_cast<uint64_t>(c->r[4]) << 32) | static_cast<uint64_t>(c->r[0]));
    int32_t idx = -1;
    const uint32_t r = wait_sync_n(hs.empty() ? nullptr : hs.data(),
                                   static_cast<int32_t>(count),
                                   c->r[3] != 0u, timeout, &idx);
    c->r[0] = r;
    c->r[1] = static_cast<uint32_t>(idx);
    notify_wait_wake(hs.data(), static_cast<int32_t>(count), r, idx);
}

// SVC 0x27 DuplicateHandle: r1 = original handle. Out: r1 = new handle.
void svc_duplicate_handle(CPUContext* c) {
    auto obj = process_handle_table().get(c->r[1]);
    if (!obj) {
        c->r[0] = kErrInvalidHandle;
        return;
    }
    const uint32_t h = process_handle_table().add(obj);
    c->r[0] = 0;
    c->r[1] = h;
}

// SVC 0x2D ConnectToPort: r1 = guest pointer to port name. Out: r1 = session handle. Dispatcher guarantees g_connect is set.
void svc_connect_to_port(CPUContext* c) {
    std::string name = read_guest_string(c->r[1], 8u);
    uint32_t out = 0;
    const uint32_t r = g_connect(name, &out);
    c->r[0] = r;
    c->r[1] = out;
}

// SVC 0x35 GetProcessId: r1 = process handle. Out: r1 = process id.
void svc_get_process_id(CPUContext* c) {
    if (c->r[1] != kPseudoCurrentProcess) {
        c->r[0] = kErrInvalidHandle;
        return;
    }
    c->r[0] = 0u;
    c->r[1] = kProcessId;
}

// SVC 0x02 QueryMemory: r2 = address. Out: r1 = base, r2 = size, r3 = perm, r4 = state, r5 = page flags.
void svc_query_memory(CPUContext* c) {
    MemRegion mr{};
    const uint32_t r = query_memory(c->r[2], &mr);
    c->r[0] = r;
    c->r[1] = mr.base;
    c->r[2] = mr.size;
    c->r[3] = mr.perm;
    c->r[4] = mr.state;
    c->r[5] = 0u;
}

}  // namespace

namespace {


}  // namespace

namespace {

// Maps a shared block at addr (or confirms it is already mapped there). Returns a result code; never stops.
// Blocks created without an address have no guest mapping until the first successful map.
uint32_t map_shared_memory(KSharedMemory& shm, uint32_t addr) {
  const uint32_t guest = shm.guest_addr();
  if (guest != 0u) {
    return (addr == 0u || addr == guest) ? 0u : kErrOutOfRange;
  }

  if (addr == 0u || (addr & 0xFFFu) != 0u) {
    return kErrOutOfRange;
  }

  if (!fab::mem_is_mapped(addr)) {
    fab::mem_map(addr, shm.size(), true);
  }

  shm.set_guest_addr(addr);
  return 0u;
}

// SVC 0x1E CreateMemoryBlock: r0 = other permission, r1 = address (0 = unmapped block), r2 = size, r3 = my permission. Out: r1 = handle.
void svc_create_memory_block(CPUContext* c) {
    const uint32_t addr = c->r[1];
    const uint32_t size = c->r[2];
    if (size == 0u || (size & 0xFFFu) != 0u || (addr & 0xFFFu) != 0u) {
        c->r[0] = kErrOutOfRange;
        return;
    }

    auto shm = std::make_shared<KSharedMemory>(addr, size, c->r[3], c->r[0]);
    if (addr != 0u) {
        const uint32_t r = map_shared_memory(*shm, addr);
        if (r != 0u) {
            c->r[0] = r;
            return;
        }
    }

    const uint32_t h = process_handle_table().add(shm);
    c->r[0] = 0u;
    c->r[1] = h;
}

// SVC 0x1F MapMemoryBlock: r0 = handle, r1 = address (0 = the block's own address), r2 = my perm, r3 = other perm.
void svc_map_memory_block(CPUContext* c) {
    auto shm = dynamic_pointer_cast<KSharedMemory>(process_handle_table().get(c->r[0]));
    if (!shm) {
        c->r[0] = kErrInvalidHandle;
        return;
    }
    c->r[0] = map_shared_memory(*shm, c->r[1]);
}

// SVC 0x20 UnmapMemoryBlock: r0 = handle, r1 = address.
void svc_unmap_memory_block(CPUContext* c) {
    auto shm = std::dynamic_pointer_cast<KSharedMemory>(process_handle_table().get(c->r[0]));
    if (!shm) {
        c->r[0] = kErrInvalidHandle;
        return;
    }
    const uint32_t guest = shm->guest_addr();
    if (guest == 0u || c->r[1] != guest) {
        c->r[0] = kErrOutOfRange;
        return;
    }
    if (fab::mem_is_mapped(guest)) fab::mem_unmap(guest, shm->size());
    shm->set_guest_addr(0u);
    c->r[0] = 0u;
}

}  // namespace

uint64_t system_tick_now() {
    static const std::chrono::steady_clock::time_point epoch =
        std::chrono::steady_clock::now();

    const uint64_t ns = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - epoch).count());

    constexpr uint64_t kHz = 268111856ull;
    constexpr uint64_t kNsPerSec = 1000000000ull;

    return (ns / kNsPerSec) * kHz + (ns % kNsPerSec) * kHz / kNsPerSec;
}

namespace {

// SVC 0x28 GetSystemTick: no inputs; result u64 in r0 (low) and r1 (high).
void svc_get_system_tick(CPUContext* c) {
    const uint64_t ticks = system_tick_now();
    c->r[0] = static_cast<uint32_t>(ticks & 0xFFFFFFFFu);
    c->r[1] = static_cast<uint32_t>(ticks >> 32);
}

}  // namespace

void reset_svc_for_tests() {
    g_sink = nullptr;
    g_resolver = nullptr;
    g_connect = nullptr;
    g_request = nullptr;
    g_next_tls_index = 1;
    g_trace_svc = false;
}

void set_wait_wake_hook(WaitWakeHook hook) { g_wait_hook = hook; }

}  // namespace fab::kern

extern "C" void svc_dispatch(CPUContext* c, uint32_t imm, uint32_t pc) {
    fab::kern::g_svc_pc = pc;
    fab_safe_point();
    const uint32_t fp = fab::kern::kthread_capture_fp_env();
    switch (imm) {
        case 0x01: fab::kern::svc_control_memory(c); break;
        case 0x02: fab::kern::svc_query_memory(c); break;
        case 0x03: fab::kern::svc_exit_process(c); break;
        case 0x08: fab::kern::svc_create_thread(c); break;
        case 0x09: fab::kern::svc_exit_thread(c); break;
        case 0x0A: fab::kern::svc_sleep_thread(c); break;
        case 0x13: fab::kern::svc_create_mutex(c); break;
        case 0x14: fab::kern::svc_release_mutex(c); break;
        case 0x15: fab::kern::svc_create_semaphore(c); break;
        case 0x16: fab::kern::svc_release_semaphore(c); break;
        case 0x17: fab::kern::svc_create_event(c); break;
        case 0x18: fab::kern::svc_signal_event(c); break;
        case 0x19: fab::kern::svc_clear_event(c); break;
        case 0x1A: fab::kern::svc_create_timer(c); break;
        case 0x1B: fab::kern::svc_set_timer(c); break;
        case 0x1C: fab::kern::svc_cancel_timer(c); break;
        case 0x1D: fab::kern::svc_clear_timer(c); break;
        case 0x1E: fab::kern::svc_create_memory_block(c); break;
        case 0x1F: fab::kern::svc_map_memory_block(c); break;
        case 0x20: fab::kern::svc_unmap_memory_block(c); break;
        case 0x21: fab::kern::svc_create_address_arbiter(c); break;
        case 0x22: fab::kern::svc_arbitrate_address(c); break;
        case 0x23: fab::kern::svc_close_handle(c); break;
        case 0x24: fab::kern::svc_wait_sync1(c); break;
        case 0x25: fab::kern::svc_wait_sync_n(c); break;
        case 0x27: fab::kern::svc_duplicate_handle(c); break;
        case 0x28: fab::kern::svc_get_system_tick(c); break;
        case 0x2D: if (fab::kern::g_connect == nullptr) fab::kern::unimpl_svc(imm, pc); fab::kern::svc_connect_to_port(c); break;
        case 0x32: if (fab::kern::g_request == nullptr) fab::kern::unimpl_svc(imm, pc); fab::kern::svc_send_sync_request(c); break;
        case 0x35: fab::kern::svc_get_process_id(c); break;
        case 0x38: fab::kern::svc_get_resource_limit(c); break;
        case 0x3A: fab::kern::svc_get_resource_limit_values(c); break;
        case 0x3C: fab::kern::svc_break(c); break;
        case 0x3D: fab::kern::svc_output_debug_string(c); break;
        default: fab::kern::unimpl_svc(imm, pc); break;
    }
    if (fab::kern::g_trace_svc) {
        char buf[176];
        const fab::kern::KThread* cur = fab::kern::Scheduler::get().current();
        const uint32_t tid = cur ? cur->id : 0u;
        std::snprintf(buf, sizeof(buf), "[t%u] SVC 0x%02X %s -> 0x%08X",
                      tid, imm, fab::kern::svc_name(imm), c->r[0]);
        fab::kern::log_line(buf);
    }
    fab::kern::kthread_restore_fp_env(fp);
}
