#include "runtime/memory.hpp"
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <vector>
#include "fabstyle/dispatch.h"
#include "fabstyle/mem.h"
#include "runtime/guest_control.hpp"

namespace fab {

static CPUContext* (*g_ctx_cb)() = nullptr;
// Sorted copy of the generated function table, keyed by host function pointer. It is filled by
// fault_set_func_table from the executable, so this object never references g_func_table.
static std::vector<FuncEntry> g_by_host;

void fault_set_func_table(const FuncEntry* tab, size_t n) {
    g_by_host.assign(tab, tab + n);
    std::sort(g_by_host.begin(), g_by_host.end(), [](const FuncEntry& a, const FuncEntry& b) {
        return reinterpret_cast<uintptr_t>(a.fn) < reinterpret_cast<uintptr_t>(b.fn);
    });
}

// Entry with the greatest host fn pointer <= rip, or nullptr.
static const FuncEntry* guest_func_for_host(uintptr_t rip) {
    auto it = std::upper_bound(g_by_host.begin(), g_by_host.end(), rip,
        [](uintptr_t v, const FuncEntry& e) { return v < reinterpret_cast<uintptr_t>(e.fn); });
    return it == g_by_host.begin() ? nullptr : &*(it - 1);
}

static LONG CALLBACK fault_handler(PEXCEPTION_POINTERS p) {
    if (!p || !p->ExceptionRecord || !g_mem_base) return EXCEPTION_CONTINUE_SEARCH;
    const EXCEPTION_RECORD* er = p->ExceptionRecord;
    if (er->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || er->NumberParameters < 2)
        return EXCEPTION_CONTINUE_SEARCH;

    const uint64_t fa = static_cast<uint64_t>(er->ExceptionInformation[1]);
    const uint64_t base = reinterpret_cast<uintptr_t>(g_mem_base);
    if (fa < base || fa >= base + 0x100000000ull + 0x10000ull) return EXCEPTION_CONTINUE_SEARCH;

    const uint32_t addr = static_cast<uint32_t>(fa - base);
    // Best effort: generated code does not keep ctx->r[15] up to date, so this
    // is the last value written, not necessarily the faulting instruction.
    CPUContext* ctx = g_ctx_cb ? g_ctx_cb() : nullptr;
    const uint32_t pc = ctx ? ctx->r[15] : 0u;
    const uintptr_t rip = static_cast<uintptr_t>(p->ContextRecord->Rip);
    const FuncEntry* fe = guest_func_for_host(rip);
    char msg[256];
    if (fe)
        std::snprintf(msg, sizeof msg, "GUEST FAULT addr=0x%08X last_pc_write=0x%08X host_rip=0x%016llX guest_fn=0x%08X",
                      addr, pc, static_cast<unsigned long long>(rip), fe->addr);
    else
        std::snprintf(msg, sizeof msg, "GUEST FAULT addr=0x%08X last_pc_write=0x%08X host_rip=0x%016llX guest_fn=none",
                      addr, pc, static_cast<unsigned long long>(rip));
    std::fprintf(stderr, "%s\n", msg);
    std::fflush(stderr);
    // Armed (windowed or headless runner): records the fault and resumes at the runner; no return.
    stop_from_exception(5, msg);
    ExitProcess(5);
}

void fault_install(CPUContext* (*current_ctx)()) {
    g_ctx_cb = current_ctx;
    AddVectoredExceptionHandler(1, fault_handler);
}

}  // namespace fab
