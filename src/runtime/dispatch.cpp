#include <cstdio>
#include <unordered_set>
#include "fabstyle/dispatch.h"
#include "runtime/interpreter.hpp"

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
    uint32_t a = target & ~1u;
    if (GuestFunc fn = lookup_func(a)) { fn(ctx); return; }
    if (target & 1u) fab_fatal_thumb(a);
    // Single guest-thread model: no locking.
    static std::unordered_set<uint32_t> seen;
    if (seen.insert(a).second) std::fprintf(stderr, "INTERP fallback 0x%08X\n", a);
    fab::interp_run(ctx, a, ctx->r[14]);
}

extern "C" void dispatch_jump(CPUContext* ctx, uint32_t target, uint32_t lr0, uint32_t sp0)
{
    const uint32_t a = target & ~1u;
    if (target & 1u) fab_fatal_thumb(a);
    if (GuestFunc fn = lookup_func(a)) {   // tail call: the callee returns to the current r14
        fn(ctx);
        return;
    }
    static std::unordered_set<uint32_t> seen;
    if (seen.insert(a).second) std::fprintf(stderr, "INTERP jump fallback 0x%08X\n", a);
    fab::interp_run_until(ctx, a, lr0, sp0);
}
