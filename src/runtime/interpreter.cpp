#include "runtime/interpreter.hpp"
#include "fabstyle/arm_exec.h"
#include "fabstyle/dispatch.h"
#include "fabstyle/mem.h"

namespace fab {

namespace {

// Does this (condition-passed) instruction write R15 through the generic helpers?
bool writes_pc_dataproc(uint32_t insn)
{
    if ((insn >> 26) & 3u) return false;
    if (((insn >> 12) & 15u) != 15u) return false;
    bool imm = (insn >> 25) & 1u;
    if (!imm && (insn & 0x80u) && (insn & 0x10u)) return false;       // mul / halfword / swp
    if (((insn >> 23) & 3u) == 2u && !((insn >> 20) & 1u)) return false;  // misc (mrs/msr/movw/...)
    return true;
}
bool writes_pc_ldr(uint32_t insn)
{
    return ((insn >> 26) & 3u) == 1u && ((insn >> 20) & 1u) && !((insn >> 22) & 1u) &&
           ((insn >> 12) & 15u) == 15u && !(((insn >> 25) & 1u) && (insn & 0x10u));
}
bool writes_pc_ldm(uint32_t insn)
{
    return ((insn >> 25) & 7u) == 4u && ((insn >> 20) & 1u) && ((insn >> 15) & 1u);
}

}  // namespace

void interp_run_until(CPUContext* ctx, uint32_t pc, uint32_t stop_pc, uint32_t stop_sp)
{
    for (;;) {
        if (pc == stop_pc && ctx->r[13] == stop_sp) return;
        if (pc & 1u) fab_fatal_thumb(pc & ~1u);

        const uint32_t insn = MEM_READ32(pc);
        const uint32_t cond = insn >> 28;
        ctx->r[15] = pc + 8;

        uint32_t next = pc + 4;
        uint32_t target = 0;
        int kind = 0;   // 0 none, 1 call (BL/BLX), 2 jump

        if (cond == 15u) {
            if (((insn >> 25) & 7u) == 5u) {   // BLX imm (always executes)
                target = pc + 8 + (uint32_t)((int32_t)(insn << 8) >> 6) + ((insn >> 23) & 2u);
                fab_fatal_thumb(target & ~1u); // BLX imm always switches to Thumb
            }
            arm_exec_normal(ctx, insn, pc + 8);
            pc = next;
            continue;
        }
        if (!arm_cond_pass(ctx, cond)) { pc = next; continue; }

        if (((insn >> 25) & 7u) == 5u) {                       // B / BL
            target = pc + 8 + (uint32_t)((int32_t)(insn << 8) >> 6);
            kind = ((insn >> 24) & 1u) ? 1 : 2;
        } else if ((insn & 0x0FFFFFD0u) == 0x012FFF10u) {      // BX / BLX reg
            target = ctx->r[insn & 15u];
            kind = (insn & 0x20u) ? 1 : 2;
        } else if (((insn >> 24) & 15u) == 15u) {              // SVC
            svc_dispatch(ctx, insn & 0xFFFFFFu, pc);
            pc = next;
            continue;
        } else if (writes_pc_dataproc(insn)) {
            arm_exec_normal(ctx, insn, pc + 8);
            target = ctx->r[15] & ~3u; kind = 2;                // no interworking
        } else if (writes_pc_ldr(insn) || writes_pc_ldm(insn)) {
            arm_exec_normal(ctx, insn, pc + 8);
            target = ctx->r[15]; kind = 2;                      // bit0 -> Thumb
        } else {
            arm_exec_normal(ctx, insn, pc + 8);
            pc = next;
            continue;
        }

        if (kind == 1) ctx->r[14] = pc + 4;
        if (target & 1u) fab_fatal_thumb(target & ~1u);
        if (kind == 1) {
            if (GuestFunc fn = lookup_func(target)) { fn(ctx); next = pc + 4; }
            else next = target;
        } else if (target == stop_pc && ctx->r[13] == stop_sp) {
            return;
        } else if (GuestFunc fn = lookup_func(target)) {
            // Tail transfer into native code: the callee returns to our caller's LR.
            uint32_t ret = ctx->r[14];
            fn(ctx);
            next = ret;
        } else {
            next = target;
        }
        pc = next;
    }
}

void interp_run(CPUContext* ctx, uint32_t pc, uint32_t stop_pc)
{
    interp_run_until(ctx, pc, stop_pc, ctx->r[13]);
}

}  // namespace fab
