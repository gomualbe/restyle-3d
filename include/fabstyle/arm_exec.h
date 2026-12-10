#ifndef FABSTYLE_ARM_EXEC_H
#define FABSTYLE_ARM_EXEC_H
/*
 * ARM (ARMv6K, ARM mode) instruction semantics, shared by the interpreter and generated code.
 * Pure C11, static inline only.
 *
 * Every arm_exec_* helper has the signature (CPUContext* c, uint32_t insn, uint32_t pc) where
 * pc is the instruction address + 8 (the value R15 reads as). R15 is treated as an ordinary
 * destination: the helper writes the new value to c->r[15] and the caller uses it as the
 * branch target. The caller evaluates the condition field (arm_cond_pass) beforehand.
 */
#include <stdint.h>
#include <stdlib.h>
#include "fabstyle/cpu_context.h"
#include "fabstyle/mem.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Prints "unimplemented insn 0x%08X" to stderr and exits with code 4. */
void fab_unimplemented(uint32_t insn);

/* ---- conditions ---- */
static inline int arm_cond_pass(const CPUContext* c, uint32_t cond)
{
    switch (cond & 0xFu) {
    case 0x0: return c->z == 1;
    case 0x1: return c->z == 0;
    case 0x2: return c->c == 1;
    case 0x3: return c->c == 0;
    case 0x4: return c->n == 1;
    case 0x5: return c->n == 0;
    case 0x6: return c->v == 1;
    case 0x7: return c->v == 0;
    case 0x8: return (c->c == 1) && (c->z == 0);
    case 0x9: return (c->c == 0) || (c->z == 1);
    case 0xA: return c->n == c->v;
    case 0xB: return c->n != c->v;
    case 0xC: return (c->z == 0) && (c->n == c->v);
    case 0xD: return (c->z == 1) || (c->n != c->v);
    default:  return 1;   /* 0xE = AL; 0xF handled by later code */
    }
}

static inline uint32_t arm_reg(const CPUContext* c, uint32_t n, uint32_t pc_value)
{
    return n == 15u ? pc_value : c->r[n];
}

static inline uint32_t arm_ror32(uint32_t v, uint32_t n)
{
    n &= 31u;
    return n ? (v >> n) | (v << (32u - n)) : v;
}

/* ---- shifter (ARM ARM A5.1) ---- */

/* Rotated 8-bit immediate operand. */
static inline uint32_t arm_shifter_imm(const CPUContext* c, uint32_t insn, uint32_t* carry)
{
    uint32_t rot = ((insn >> 8) & 0xFu) * 2u;
    uint32_t v = arm_ror32(insn & 0xFFu, rot);
    *carry = rot ? (v >> 31) : c->c;
    return v;
}

/* Immediate-shifted register: type = bits 6:5, amount = bits 11:7. */
static inline uint32_t arm_shift_by_imm(const CPUContext* c, uint32_t rm, uint32_t type,
                                        uint32_t amt, uint32_t* carry)
{
    switch (type & 3u) {
    case 0: /* LSL */
        if (amt == 0) { *carry = c->c; return rm; }
        *carry = (rm >> (32u - amt)) & 1u;
        return rm << amt;
    case 1: /* LSR, #0 means #32 */
        if (amt == 0) { *carry = rm >> 31; return 0; }
        *carry = (rm >> (amt - 1u)) & 1u;
        return rm >> amt;
    case 2: /* ASR, #0 means #32 */
        if (amt == 0) { *carry = rm >> 31; return (uint32_t)((int32_t)rm >> 31); }
        *carry = (rm >> (amt - 1u)) & 1u;
        return (uint32_t)((int32_t)rm >> amt);
    default: /* ROR, #0 means RRX */
        if (amt == 0) { *carry = rm & 1u; return (c->c << 31) | (rm >> 1); }
        *carry = (rm >> (amt - 1u)) & 1u;
        return arm_ror32(rm, amt);
    }
}

/* Register-shifted register: amount = Rs[7:0]. */
static inline uint32_t arm_shift_by_reg(const CPUContext* c, uint32_t rm, uint32_t type,
                                        uint32_t rs, uint32_t* carry)
{
    uint32_t amt = rs & 0xFFu;
    if (amt == 0) { *carry = c->c; return rm; }
    switch (type & 3u) {
    case 0: /* LSL */
        if (amt < 32u)  { *carry = (rm >> (32u - amt)) & 1u; return rm << amt; }
        if (amt == 32u) { *carry = rm & 1u; return 0; }
        *carry = 0; return 0;
    case 1: /* LSR */
        if (amt < 32u)  { *carry = (rm >> (amt - 1u)) & 1u; return rm >> amt; }
        if (amt == 32u) { *carry = rm >> 31; return 0; }
        *carry = 0; return 0;
    case 2: /* ASR */
        if (amt < 32u)  { *carry = (rm >> (amt - 1u)) & 1u; return (uint32_t)((int32_t)rm >> amt); }
        *carry = rm >> 31; return (uint32_t)((int32_t)rm >> 31);
    default: /* ROR */
        if ((amt & 31u) == 0) { *carry = rm >> 31; return rm; }
        *carry = (rm >> ((amt & 31u) - 1u)) & 1u;
        return arm_ror32(rm, amt);
    }
}

/* Full data-processing shifter operand (insn bit 25 = immediate form). */
static inline uint32_t arm_shifter_operand(const CPUContext* c, uint32_t insn, uint32_t pc,
                                           uint32_t* carry)
{
    if (insn & (1u << 25)) return arm_shifter_imm(c, insn, carry);
    if (insn & (1u << 4)) { /* register shift: R15 reads as addr+12 */
        uint32_t rm = arm_reg(c, insn & 0xFu, pc + 4u);
        uint32_t rs = arm_reg(c, (insn >> 8) & 0xFu, pc + 4u);
        return arm_shift_by_reg(c, rm, (insn >> 5) & 3u, rs, carry);
    }
    return arm_shift_by_imm(c, arm_reg(c, insn & 0xFu, pc), (insn >> 5) & 3u,
                            (insn >> 7) & 0x1Fu, carry);
}

/* ---- data processing ---- */
static inline void arm_set_nz(CPUContext* c, uint32_t res)
{
    c->n = res >> 31;
    c->z = res == 0;
}

static inline void arm_exec_dataproc(CPUContext* c, uint32_t insn, uint32_t pc)
{
    uint32_t op = (insn >> 21) & 0xFu;
    uint32_t s = (insn >> 20) & 1u;
    uint32_t rn_idx = (insn >> 16) & 0xFu;
    uint32_t rd = (insn >> 12) & 0xFu;
    int test = (op >= 8u && op <= 11u);
    uint32_t sh_carry;
    uint32_t b = arm_shifter_operand(c, insn, pc, &sh_carry);
    uint32_t a = arm_reg(c, rn_idx, (!(insn & (1u << 25)) && (insn & (1u << 4))) ? pc + 4u : pc);
    uint32_t res = 0;
    uint32_t cf = c->c, vf = c->v;
    int arith = 0;
    uint64_t r64 = 0;

    if (s && rd == 15u && !test) { fab_unimplemented(insn); return; }

    switch (op) {
    case 0x0: case 0x8: res = a & b; break;           /* AND, TST */
    case 0x1: case 0x9: res = a ^ b; break;           /* EOR, TEQ */
    case 0x2: case 0xA: arith = 1; r64 = (uint64_t)a + (uint64_t)(uint32_t)~b + 1u; break; /* SUB, CMP */
    case 0x3: arith = 1; r64 = (uint64_t)b + (uint64_t)(uint32_t)~a + 1u; break;           /* RSB */
    case 0x4: case 0xB: arith = 1; r64 = (uint64_t)a + b; break;                           /* ADD, CMN */
    case 0x5: arith = 1; r64 = (uint64_t)a + b + c->c; break;                              /* ADC */
    case 0x6: arith = 1; r64 = (uint64_t)a + (uint64_t)(uint32_t)~b + c->c; break;         /* SBC */
    case 0x7: arith = 1; r64 = (uint64_t)b + (uint64_t)(uint32_t)~a + c->c; break;         /* RSC */
    case 0xC: res = a | b; break;                     /* ORR */
    case 0xD: res = b; break;                         /* MOV */
    case 0xE: res = a & ~b; break;                    /* BIC */
    default:  res = ~b; break;                        /* MVN */
    }

    if (arith) {
        uint32_t x, y;
        res = (uint32_t)r64;
        cf = (uint32_t)(r64 >> 32) & 1u;
        /* operands as actually added, for the overflow test */
        switch (op) {
        case 0x2: case 0xA: x = a; y = ~b; break;
        case 0x3: x = b; y = ~a; break;
        case 0x6: x = a; y = ~b; break;
        case 0x7: x = b; y = ~a; break;
        default:  x = a; y = b; break;
        }
        vf = ((~(x ^ y) & (x ^ res)) >> 31) & 1u;
    } else {
        cf = sh_carry;
    }

    if (s) {
        arm_set_nz(c, res);
        c->c = cf;
        if (arith) c->v = vf;
    }
    if (!test) c->r[rd] = res;
}

/* ---- multiplies ---- */
static inline int32_t arm_half(uint32_t v, uint32_t top)
{
    return top ? (int32_t)(int16_t)(v >> 16) : (int32_t)(int16_t)v;
}

static inline void arm_exec_multiply(CPUContext* c, uint32_t insn, uint32_t pc)
{
    uint32_t s = (insn >> 20) & 1u;
    uint32_t rm_i = insn & 0xFu, rs_i = (insn >> 8) & 0xFu;
    uint32_t rm = arm_reg(c, rm_i, pc), rs = arm_reg(c, rs_i, pc);
    uint32_t hi_i = (insn >> 16) & 0xFu, lo_i = (insn >> 12) & 0xFu;
    (void)pc;

    if (((insn >> 24) & 0xFu) == 1u) {
        /* halfword multiplies: 0001 0 op 0 ... 1 y x 0 Rn */
        uint32_t op = (insn >> 21) & 3u;
        uint32_t x = (insn >> 5) & 1u, y = (insn >> 6) & 1u;
        int32_t prod;
        int64_t acc;
        switch (op) {
        case 0: /* SMLAxy */
            prod = arm_half(rm, x) * arm_half(rs, y);
            acc = (int64_t)prod + (int32_t)c->r[lo_i];
            if (acc != (int32_t)acc) c->q = 1;
            c->r[hi_i] = (uint32_t)acc;
            break;
        case 1: /* SMLAWy (bit5=0) / SMULWy (bit5=1) */
            prod = (int32_t)(((int64_t)(int32_t)rm * arm_half(rs, y)) >> 16);
            if (x) { c->r[hi_i] = (uint32_t)prod; }
            else {
                acc = (int64_t)prod + (int32_t)c->r[lo_i];
                if (acc != (int32_t)acc) c->q = 1;
                c->r[hi_i] = (uint32_t)acc;
            }
            break;
        case 2: { /* SMLALxy */
            uint64_t cur = ((uint64_t)c->r[hi_i] << 32) | c->r[lo_i];
            int64_t p = (int64_t)(arm_half(rm, x) * arm_half(rs, y));
            cur += (uint64_t)p;
            c->r[lo_i] = (uint32_t)cur;
            c->r[hi_i] = (uint32_t)(cur >> 32);
            break;
        }
        default: /* SMULxy */
            c->r[hi_i] = (uint32_t)(arm_half(rm, x) * arm_half(rs, y));
            break;
        }
        return;
    }

    switch ((insn >> 21) & 0x7Fu) {
    case 0: case 1: { /* MUL / MLA: Rd = bits 19:16, Rn(acc) = bits 15:12 */
        uint32_t res = rm * rs;
        if (insn & (1u << 21)) res += c->r[lo_i];
        c->r[hi_i] = res;
        if (s) arm_set_nz(c, res);
        return;
    }
    case 2: { /* UMAAL: RdHi = 19:16, RdLo = 15:12 */
        uint64_t res = (uint64_t)rm * rs + c->r[lo_i] + c->r[hi_i];
        c->r[lo_i] = (uint32_t)res;
        c->r[hi_i] = (uint32_t)(res >> 32);
        return;
    }
    case 4: case 5: case 6: case 7: { /* UMULL/UMLAL/SMULL/SMLAL */
        uint64_t res;
        if (insn & (1u << 22)) res = (uint64_t)((int64_t)(int32_t)rm * (int64_t)(int32_t)rs);
        else                   res = (uint64_t)rm * rs;
        if (insn & (1u << 21)) res += ((uint64_t)c->r[hi_i] << 32) | c->r[lo_i];
        c->r[lo_i] = (uint32_t)res;
        c->r[hi_i] = (uint32_t)(res >> 32);
        if (s) { c->n = (uint32_t)(res >> 63); c->z = res == 0; }
        return;
    }
    default:
        fab_unimplemented(insn);
    }
}

/* ---- single / halfword / dual loads and stores ---- */
static inline void arm_exec_ldst(CPUContext* c, uint32_t insn, uint32_t pc)
{
    uint32_t p = (insn >> 24) & 1u, u = (insn >> 23) & 1u, w = (insn >> 21) & 1u;
    uint32_t l = (insn >> 20) & 1u;
    uint32_t rn = (insn >> 16) & 0xFu, rd = (insn >> 12) & 0xFu;
    uint32_t base = arm_reg(c, rn, pc);
    uint32_t off, addr, newbase;
    int wb;

    if (((insn >> 25) & 7u) == 3u) {
        /* register offset, shifted by immediate (carry unused) */
        uint32_t dummy;
        off = arm_shift_by_imm(c, arm_reg(c, insn & 0xFu, pc), (insn >> 5) & 3u,
                               (insn >> 7) & 0x1Fu, &dummy);
    } else if (((insn >> 25) & 7u) == 2u) {
        off = insn & 0xFFFu;
    } else if (insn & (1u << 22)) {          /* halfword forms, immediate offset */
        off = ((insn >> 4) & 0xF0u) | (insn & 0xFu);
    } else {
        off = arm_reg(c, insn & 0xFu, pc);
    }
    newbase = u ? base + off : base - off;
    addr = p ? newbase : base;
    wb = (!p) || w;

    if (((insn >> 26) & 3u) == 1u) {
        /* LDR/STR/LDRB/STRB */
        uint32_t b = (insn >> 22) & 1u;
        if (l) {
            uint32_t v = b ? MEM_READ8(addr) : MEM_READ32(addr);
            if (wb) c->r[rn] = newbase;
            c->r[rd] = v;
        } else {
            uint32_t v = arm_reg(c, rd, pc);
            if (b) MEM_WRITE8(addr, v); else MEM_WRITE32(addr, v);
            if (wb) c->r[rn] = newbase;
        }
        return;
    }

    {
        uint32_t sh = (insn >> 5) & 3u;
        if (l) {
            uint32_t v;
            switch (sh) {
            case 1:  v = MEM_READ16(addr); break;
            case 2:  v = (uint32_t)(int32_t)(int8_t)MEM_READ8(addr); break;
            default: v = (uint32_t)(int32_t)(int16_t)MEM_READ16(addr); break;
            }
            if (wb) c->r[rn] = newbase;
            c->r[rd] = v;
        } else if (sh == 1) {
            MEM_WRITE16(addr, arm_reg(c, rd, pc));
            if (wb) c->r[rn] = newbase;
        } else if (sh == 2) {                /* LDRD */
            uint32_t lo = MEM_READ32(addr), hi = MEM_READ32(addr + 4u);
            if (wb) c->r[rn] = newbase;
            c->r[rd] = lo;
            c->r[rd + 1u] = hi;
        } else {                             /* STRD */
            MEM_WRITE32(addr, arm_reg(c, rd, pc));
            MEM_WRITE32(addr + 4u, arm_reg(c, rd + 1u, pc));
            if (wb) c->r[rn] = newbase;
        }
    }
}

/* ---- load/store multiple ---- */
static inline void arm_exec_ldstm(CPUContext* c, uint32_t insn, uint32_t pc)
{
    uint32_t p = (insn >> 24) & 1u, u = (insn >> 23) & 1u, w = (insn >> 21) & 1u;
    uint32_t l = (insn >> 20) & 1u;
    uint32_t rn = (insn >> 16) & 0xFu, list = insn & 0xFFFFu;
    uint32_t base = c->r[rn];
    uint32_t n = 0, i, addr, newbase;

    if ((insn & (1u << 22)) || list == 0 || rn == 15u) { fab_unimplemented(insn); return; }
    for (i = 0; i < 16u; i++) n += (list >> i) & 1u;

    newbase = u ? base + 4u * n : base - 4u * n;
    addr = u ? (p ? base + 4u : base) : (p ? base - 4u * n : base - 4u * n + 4u);
    addr &= ~3u;

    if (l && w) c->r[rn] = newbase;   /* loaded value wins if Rn is in the list */
    for (i = 0; i < 16u; i++) {
        if (!((list >> i) & 1u)) continue;
        if (l) c->r[i] = MEM_READ32(addr);
        else   MEM_WRITE32(addr, i == 15u ? pc : c->r[i]);   /* STM stores the original base */
        addr += 4u;
    }
    if (!l && w) c->r[rn] = newbase;
}

/* ---- misc: CLZ, SWP/SWPB, MRS, MSR ---- */
static inline void arm_exec_misc(CPUContext* c, uint32_t insn, uint32_t pc)
{
    uint32_t rd = (insn >> 12) & 0xFu;

    if ((insn & 0x0FFF0FF0u) == 0x016F0F10u) {              /* CLZ */
        uint32_t v = arm_reg(c, insn & 0xFu, pc), n = 0;
        if (v == 0) n = 32;
        else while (!(v & 0x80000000u)) { v <<= 1; n++; }
        c->r[rd] = n;
    } else if ((insn & 0x0FB00FF0u) == 0x01000090u) {       /* SWP / SWPB */
        uint32_t addr = arm_reg(c, (insn >> 16) & 0xFu, pc);
        uint32_t src = arm_reg(c, insn & 0xFu, pc);
        if (insn & (1u << 22)) {
            uint32_t t = MEM_READ8(addr);
            MEM_WRITE8(addr, src);
            c->r[rd] = t;
        } else {
            uint32_t t;
            addr &= ~3u;
            t = MEM_READ32(addr);
            MEM_WRITE32(addr, src);
            c->r[rd] = t;
        }
    } else if ((insn & 0x0FBF0FFFu) == 0x010F0000u) {       /* MRS (CPSR only) */
        if (insn & (1u << 22)) { fab_unimplemented(insn); return; }
        c->r[rd] = (c->n << 31) | (c->z << 30) | (c->c << 29) | (c->v << 28) | (c->q << 27)
                 | ((c->ge & 0xFu) << 16) | (c->thumb << 5) | 0x10u;   /* user mode */
    } else if ((insn & 0x0FB0F000u) == 0x0320F000u || (insn & 0x0FB0FFF0u) == 0x0120F000u) {
        uint32_t v, mask = (insn >> 16) & 0xFu;              /* MSR (CPSR flag fields only) */
        if (insn & (1u << 22)) { fab_unimplemented(insn); return; }
        if (insn & (1u << 25)) { uint32_t d; v = arm_shifter_imm(c, insn, &d); }
        else v = arm_reg(c, insn & 0xFu, pc);
        if (mask & 8u) {
            c->n = (v >> 31) & 1u; c->z = (v >> 30) & 1u; c->c = (v >> 29) & 1u;
            c->v = (v >> 28) & 1u; c->q = (v >> 27) & 1u;
        }
        if (mask & 4u) c->ge = (v >> 16) & 0xFu;
        /* control/extension fields (mode, T, interrupt masks) are ignored in user mode */
    } else {
        fab_unimplemented(insn);
    }
}

#ifdef __cplusplus
}
#endif
#endif
