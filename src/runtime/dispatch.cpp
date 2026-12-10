#include <cstdio>
#include <unordered_set>
#include "fabstyle/dispatch.h"
#include "fabstyle/guest_control.h"
#include "runtime/interpreter.hpp"

extern "C" int fab_trace_calls = 0;   // --trace-calls: log every function reached via dispatch

extern "C" GuestFunc lookup_func(uint32_t addr)
{
    size_t lo = 0, hi = g_func_count;
    while (lo < hi) {
        size_t mid = lo + ((hi - lo) >> 1);
        uint32_t cur = g_func_table[mid].addr;
        if (cur == addr) return g_func_table[mid].fn;
        if (cur < addr) lo = mid + 1; else hi = mid;
    }
    return nullptr;
}

extern "C" void dispatch_indirect(CPUContext* ctx, uint32_t target)
{
    fab_safe_point();
    const uint32_t a = target & ~1u;
    if (target & 1u) fab_fatal_thumb(a);                 // Thumb target: never a registered ARM start
    if (GuestFunc fn = lookup_func(a)) {
        if (fab_trace_calls) std::fprintf(stderr, "CALL 0x%08X\n", a);
        fn(ctx);
        return;
    }
    // Single guest-thread model: no locking.
    static std::unordered_set<uint32_t> seen;
    if (seen.insert(a).second) std::fprintf(stderr, "INTERP fallback 0x%08X\n", a);
    fab::interp_run(ctx, a, ctx->r[14]);
}

extern "C" void interp_run_c(CPUContext* ctx, uint32_t pc, uint32_t stop_pc)
{
    fab::interp_run(ctx, pc, stop_pc);
}

extern "C" void dispatch_jump(CPUContext* ctx, uint32_t target, uint32_t lr0, uint32_t sp0)
{
    fab_safe_point();
    if (target == lr0 && ctx->r[13] == sp0) return;   // plain return to the entry continuation
    const uint32_t a = target & ~1u;
    if (target & 1u) fab_fatal_thumb(a);
    if (GuestFunc fn = lookup_func(a)) {
        if (fab_trace_calls) std::fprintf(stderr, "CALL 0x%08X\n", a);
        // jump to a real start; if it returns to an in-function continuation (r14 != lr0),
        // or with the stack moved, finish that continuation in the interpreter
        const uint32_t ret = ctx->r[14];
        fn(ctx);
        if (ret != lr0 || ctx->r[13] != sp0) fab::interp_run_until(ctx, ret, lr0, sp0);
        return;
    }
    static std::unordered_set<uint32_t> seen;
    if (seen.insert(a).second) std::fprintf(stderr, "INTERP jump fallback 0x%08X\n", a);
    fab::interp_run_until(ctx, a, lr0, sp0);
}
