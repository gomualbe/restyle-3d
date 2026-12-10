#include "runtime/memory.hpp"
#include <windows.h>
#include <cstdio>
#include "fabstyle/mem.h"

namespace fab {

static CPUContext* (*g_ctx_cb)() = nullptr;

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
    std::fprintf(stderr, "GUEST FAULT addr=0x%08X pc=0x%08X\n", addr, pc);
    std::fflush(stderr);
    ExitProcess(3);
}

void fault_install(CPUContext* (*current_ctx)()) {
    g_ctx_cb = current_ctx;
    AddVectoredExceptionHandler(1, fault_handler);
}

}  // namespace fab
