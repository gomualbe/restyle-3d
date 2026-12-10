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
#include "fabstyle/arm_exec_vfp.h"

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
        if (!l && sh >= 2u && (rd & 1u)) { fab_unimplemented(insn); return; }   /* LDRD/STRD, odd Rt */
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

/* ---- ARMv6 media instructions ---- */
static inline int64_t arm_sat_signed(CPUContext* c, int64_t v, uint32_t bits)
{
    int64_t mx = ((int64_t)1 << (bits - 1u)) - 1, mn = -mx - 1;
    if (v > mx) { c->q = 1; return mx; }
    if (v < mn) { c->q = 1; return mn; }
    return v;
}

static inline int64_t arm_sat_unsigned(CPUContext* c, int64_t v, uint32_t bits)
{
    int64_t mx = ((int64_t)1 << bits) - 1;
    if (v > mx) { c->q = 1; return mx; }
    if (v < 0) { c->q = 1; return 0; }
    return v;
}

/* Parallel add/subtract. prefix = insn[22:20] (1 S, 2 Q, 3 SH, 5 U, 6 UQ, 7 UH), op2 = insn[7:5]
 * (0 ADD16, 1 ASX, 2 SAX, 3 SUB16, 4 ADD8, 7 SUB8). Returns 0 in *ok on an undefined encoding. */
static inline uint32_t arm_parallel_addsub(CPUContext* c, uint32_t prefix, uint32_t op2,
                                           uint32_t rn, uint32_t rm, int* ok)
{
    uint32_t mode = prefix & 3u;                 /* 1 flags, 2 saturate, 3 halve */
    int sgn = (prefix >> 2) == 0u;
    uint32_t w, nl, i, res = 0, ge = 0, mask;
    *ok = 1;
    if (mode == 0u || prefix == 4u) { *ok = 0; return 0; }
    switch (op2) {
    case 0: case 1: case 2: case 3: w = 16u; nl = 2u; break;
    case 4: case 7: w = 8u; nl = 4u; break;
    default: *ok = 0; return 0;
    }
    mask = (1u << w) - 1u;
    for (i = 0; i < nl; i++) {
        uint32_t bi = (w == 16u && (op2 == 1u || op2 == 2u)) ? (1u - i) : i;   /* exchanged Rm lane */
        uint32_t av = (rn >> (i * w)) & mask, bv = (rm >> (bi * w)) & mask;
        int32_t a, b, ex;
        int add;
        if (op2 == 0u || op2 == 4u) add = 1;
        else if (op2 == 3u || op2 == 7u) add = 0;
        else if (op2 == 1u) add = (i == 1u);     /* ASX: hi adds, lo subtracts */
        else add = (i == 0u);                    /* SAX: hi subtracts, lo adds */
        if (sgn) {
            a = (int32_t)(av << (32u - w)) >> (32u - w);
            b = (int32_t)(bv << (32u - w)) >> (32u - w);
        } else { a = (int32_t)av; b = (int32_t)bv; }
        ex = add ? a + b : a - b;
        if (mode == 1u) {
            int g = sgn ? (ex >= 0) : (add ? (ex >= (int32_t)(1u << w)) : (ex >= 0));
            if (g) ge |= (w == 16u) ? (3u << (2u * i)) : (1u << i);
        } else if (mode == 2u) {
            int32_t mx = sgn ? (int32_t)((1u << (w - 1u)) - 1u) : (int32_t)mask;
            int32_t mn = sgn ? -mx - 1 : 0;
            if (ex > mx) ex = mx;
            if (ex < mn) ex = mn;
        } else {
            ex >>= 1;
        }
        res |= ((uint32_t)ex & mask) << (i * w);
    }
    if (mode == 1u) c->ge = ge;
    return res;
}

static inline uint32_t arm_bswap32(uint32_t v)
{
    return (v >> 24) | ((v >> 8) & 0xFF00u) | ((v << 8) & 0xFF0000u) | (v << 24);
}

static inline void arm_exec_media(CPUContext* c, uint32_t insn, uint32_t pc)
{
    uint32_t rd = (insn >> 12) & 0xFu, rn_i = (insn >> 16) & 0xFu, rm_i = insn & 0xFu;
    uint32_t rnv = arm_reg(c, rn_i, pc), rmv = arm_reg(c, rm_i, pc);

    if ((insn & 0x0F900FF0u) == 0x01000050u) {                /* QADD / QSUB / QDADD / QDSUB */
        uint32_t op = (insn >> 21) & 3u;
        int64_t a = (int32_t)rmv, b = (int32_t)rnv, r;
        if (op >= 2u) b = arm_sat_signed(c, 2 * b, 32);
        r = (op & 1u) ? a - b : a + b;
        c->r[rd] = (uint32_t)arm_sat_signed(c, r, 32);
        return;
    }
    if ((insn & 0x0F800F10u) == 0x06000F10u) {                /* parallel add/subtract */
        int ok;
        uint32_t r = arm_parallel_addsub(c, (insn >> 20) & 7u, (insn >> 5) & 7u, rnv, rmv, &ok);
        if (!ok) { fab_unimplemented(insn); return; }
        c->r[rd] = r;
        return;
    }
    if ((insn & 0x0FF00FF0u) == 0x06800FB0u) {                /* SEL */
        uint32_t r = 0, i;
        for (i = 0; i < 4u; i++)
            r |= (((c->ge >> i) & 1u) ? rnv : rmv) & (0xFFu << (8u * i));
        c->r[rd] = r;
        return;
    }
    if ((insn & 0x0FB00FF0u) == 0x06A00F30u) {                /* SSAT16 / USAT16 */
        uint32_t sat = (insn >> 16) & 0xFu, lo, hi;
        if (insn & (1u << 22)) {
            lo = (uint32_t)arm_sat_unsigned(c, (int16_t)rmv, sat);
            hi = (uint32_t)arm_sat_unsigned(c, (int16_t)(rmv >> 16), sat);
        } else {
            lo = (uint32_t)arm_sat_signed(c, (int16_t)rmv, sat + 1u);
            hi = (uint32_t)arm_sat_signed(c, (int16_t)(rmv >> 16), sat + 1u);
        }
        c->r[rd] = (lo & 0xFFFFu) | (hi << 16);
        return;
    }
    if ((insn & 0x0FA00030u) == 0x06A00010u) {               /* SSAT / USAT */
        uint32_t sat = (insn >> 16) & 0x1Fu, imm = (insn >> 7) & 0x1Fu;
        int64_t v;
        if (insn & (1u << 6)) v = (int32_t)rmv >> (imm ? imm : 31u);   /* ASR, #0 means #32 */
        else v = (int32_t)(rmv << imm);                                  /* LSL */
        if (insn & (1u << 22)) c->r[rd] = (uint32_t)arm_sat_unsigned(c, v, sat);
        else c->r[rd] = (uint32_t)arm_sat_signed(c, v, sat + 1u);
        return;
    }
    if ((insn & 0x0FFF0FF0u) == 0x06BF0F30u) { c->r[rd] = arm_bswap32(rmv); return; }      /* REV */
    if ((insn & 0x0FFF0FF0u) == 0x06BF0FB0u) {                                              /* REV16 */
        c->r[rd] = ((rmv & 0x00FF00FFu) << 8) | ((rmv >> 8) & 0x00FF00FFu);
        return;
    }
    if ((insn & 0x0FFF0FF0u) == 0x06FF0FB0u) {                                              /* REVSH */
        c->r[rd] = (uint32_t)(int32_t)(int16_t)(uint16_t)(((rmv & 0xFFu) << 8) | ((rmv >> 8) & 0xFFu));
        return;
    }
    if ((insn & 0x0F8003F0u) == 0x06800070u) {               /* SXT/UXT (B, H, B16) with optional add */
        uint32_t op = (insn >> 20) & 7u, rot = ((insn >> 10) & 3u) * 8u;
        uint32_t v = arm_ror32(rmv, rot);
        uint32_t acc = (rn_i == 15u) ? 0u : c->r[rn_i];
        int has_acc = rn_i != 15u;
        switch (op) {
        case 0: case 4: {                                    /* SXTB16 / UXTB16 */
            uint32_t lo, hi;
            if (op == 0u) { lo = (uint32_t)(int32_t)(int8_t)v; hi = (uint32_t)(int32_t)(int8_t)(v >> 16); }
            else { lo = v & 0xFFu; hi = (v >> 16) & 0xFFu; }
            if (has_acc) { lo += acc; hi += acc >> 16; }
            c->r[rd] = (lo & 0xFFFFu) | (hi << 16);
            return;
        }
        case 2: v = (uint32_t)(int32_t)(int8_t)v; break;     /* SXTB */
        case 3: v = (uint32_t)(int32_t)(int16_t)v; break;    /* SXTH */
        case 6: v &= 0xFFu; break;                           /* UXTB */
        case 7: v &= 0xFFFFu; break;                         /* UXTH */
        default: fab_unimplemented(insn); return;
        }
        c->r[rd] = has_acc ? acc + v : v;
        return;
    }
    if ((insn & 0x0FF00030u) == 0x06800010u) {               /* PKHBT / PKHTB */
        uint32_t imm = (insn >> 7) & 0x1Fu;
        if (insn & (1u << 6)) {                              /* PKHTB: Rm ASR imm (0 = 32) */
            uint32_t sh = (uint32_t)((int32_t)rmv >> (imm ? imm : 31u));   /* #0 means #32 */
            c->r[rd] = (rnv & 0xFFFF0000u) | (sh & 0xFFFFu);
        } else {                                             /* PKHBT: Rm LSL imm */
            c->r[rd] = ((rmv << imm) & 0xFFFF0000u) | (rnv & 0xFFFFu);
        }
        return;
    }
    if ((insn & 0x0FF000F0u) == 0x07800010u) {               /* USAD8 / USADA8 */
        uint32_t ra = (insn >> 12) & 0xFu, rd2 = (insn >> 16) & 0xFu;
        uint32_t rmm = arm_reg(c, (insn >> 8) & 0xFu, pc), rnn = arm_reg(c, insn & 0xFu, pc);
        uint32_t sum = 0, i;
        for (i = 0; i < 4u; i++) {
            int32_t x = (int32_t)((rnn >> (8u * i)) & 0xFFu), y = (int32_t)((rmm >> (8u * i)) & 0xFFu);
            sum += (uint32_t)(x > y ? x - y : y - x);
        }
        if (ra != 15u) sum += c->r[ra];
        c->r[rd2] = sum;
        return;
    }
    if ((insn & 0x0F800010u) == 0x07000010u) {               /* dual multiplies, MSW multiplies */
        uint32_t op = (insn >> 20) & 0xFu;
        uint32_t hi_i = (insn >> 16) & 0xFu, lo_i = (insn >> 12) & 0xFu;
        uint32_t rmm = arm_reg(c, (insn >> 8) & 0xFu, pc), rnn = arm_reg(c, insn & 0xFu, pc);
        uint32_t o2 = (insn >> 5) & 7u;                      /* bit 7 must be 0 for 0x70/0x74 */
        if (op == 0u || op == 4u) {                          /* SMLAD/SMLSD/SMUAD/SMUSD/SMLALD/SMLSLD */
            int32_t p1, p2;
            int64_t sum;
            uint32_t m = (o2 & 1u) ? ((rmm << 16) | (rmm >> 16)) : rmm;   /* X: swap halves of Rm */
            if (insn & 0x80u) { fab_unimplemented(insn); return; }
            p1 = (int32_t)(int16_t)rnn * (int32_t)(int16_t)m;
            p2 = (int32_t)(int16_t)(rnn >> 16) * (int32_t)(int16_t)(m >> 16);
            sum = ((insn >> 6) & 1u) ? (int64_t)p1 - p2 : (int64_t)p1 + p2;
            if (op == 0u) {
                uint32_t ra = lo_i;
                if (ra != 15u) sum += (int32_t)c->r[ra];
                if (sum != (int32_t)sum) c->q = 1;
                c->r[hi_i] = (uint32_t)sum;
            } else {
                uint64_t cur = ((uint64_t)c->r[hi_i] << 32) | c->r[lo_i];
                cur += (uint64_t)sum;
                c->r[lo_i] = (uint32_t)cur;
                c->r[hi_i] = (uint32_t)(cur >> 32);
            }
            return;
        }
        if (op == 5u) {                                      /* SMMUL/SMMLA/SMMLS */
            /* all in uint64_t: the accumulate/round steps wrap modulo 2^64 (no signed overflow) */
            uint64_t prod = (uint64_t)((int64_t)(int32_t)rnn * (int64_t)(int32_t)rmm);
            uint32_t ra = lo_i, kind = (insn >> 6) & 3u;
            uint64_t acc = (ra == 15u) ? 0u : ((uint64_t)c->r[ra] << 32);
            uint64_t r;
            if (kind == 0u) r = acc + prod;
            else if (kind == 3u) r = acc - prod;
            else { fab_unimplemented(insn); return; }
            if (insn & (1u << 5)) r += 0x80000000u;
            c->r[hi_i] = (uint32_t)(r >> 32);
            return;
        }
    }
    fab_unimplemented(insn);
}

/* ---- exclusive load/store (single-address local monitor) and CLREX ---- */
static inline void arm_exec_excl(CPUContext* c, uint32_t insn, uint32_t pc)
{
    uint32_t size = (insn >> 21) & 3u;          /* 0 word, 1 doubleword, 2 byte, 3 halfword */
    uint32_t rn = (insn >> 16) & 0xFu;
    (void)pc;
    if (insn == 0xF57FF01Fu) { c->excl_valid = 0; return; }   /* CLREX */
    if (rn == 15u) { fab_unimplemented(insn); return; }
    if ((insn & 0x0F900FFFu) == 0x01900F9Fu) {                /* LDREX{,D,B,H} */
        uint32_t rt = (insn >> 12) & 0xFu, addr = c->r[rn];
        if (size == 1u && ((rt & 1u) || rt == 14u)) { fab_unimplemented(insn); return; }
        if (rt == 15u) { fab_unimplemented(insn); return; }
        c->excl_addr = addr; c->excl_valid = 1;
        switch (size) {
        case 0: c->r[rt] = MEM_READ32(addr); break;
        case 1: c->r[rt] = MEM_READ32(addr); c->r[rt + 1u] = MEM_READ32(addr + 4u); break;
        case 2: c->r[rt] = MEM_READ8(addr); break;
        default: c->r[rt] = MEM_READ16(addr); break;
        }
        return;
    }
    if ((insn & 0x0F900FF0u) == 0x01800F90u) {                /* STREX{,D,B,H} */
        uint32_t rd = (insn >> 12) & 0xFu, rt = insn & 0xFu, addr = c->r[rn];
        int ok = c->excl_valid && c->excl_addr == addr;
        if (rd == 15u || rt == 15u || (size == 1u && ((rt & 1u) || rt == 14u))) { fab_unimplemented(insn); return; }
        if (ok) {
            switch (size) {
            case 0: MEM_WRITE32(addr, c->r[rt]); break;
            case 1: MEM_WRITE32(addr, c->r[rt]); MEM_WRITE32(addr + 4u, c->r[rt + 1u]); break;
            case 2: MEM_WRITE8(addr, c->r[rt]); break;
            default: MEM_WRITE16(addr, c->r[rt]); break;
            }
        }
        c->excl_valid = 0;
        c->r[rd] = ok ? 0u : 1u;
        return;
    }
    fab_unimplemented(insn);
}

/* ---- CP15 (user-mode subset) ---- */
static inline void arm_exec_cp15(CPUContext* c, uint32_t insn, uint32_t pc)
{
    uint32_t opc1 = (insn >> 21) & 7u, crn = (insn >> 16) & 0xFu, rt = (insn >> 12) & 0xFu;
    uint32_t opc2 = (insn >> 5) & 7u, crm = insn & 0xFu, l = (insn >> 20) & 1u;
    (void)pc;
    if (((insn >> 24) & 0xFu) != 0xEu || !(insn & 0x10u) || ((insn >> 8) & 0xFu) != 0xFu || opc1 != 0u) {
        fab_unimplemented(insn);
        return;
    }
    if (l && crn == 13u && crm == 0u && opc2 == 3u && rt != 15u) { c->r[rt] = c->tls; return; }
    if (!l && crn == 7u && ((crm == 10u && (opc2 == 4u || opc2 == 5u)) || (crm == 5u && opc2 == 4u)))
        return;                                  /* DSB / DMB / prefetch flush: no-ops */
    fab_unimplemented(insn);
}

/* Single source of truth for the class decode. arm_exec_normal and the recompiler's helper_for
 * (tools/fabstyle_tools/recomp/emit.py) must agree; tests/tools/test_arm_class.py checks it. */
enum ArmInsnClass {
    ARM_CLS_UNIMPL, ARM_CLS_EXCL, ARM_CLS_PLD_NOP, ARM_CLS_DATAPROC, ARM_CLS_MULTIPLY,
    ARM_CLS_MISC, ARM_CLS_MEDIA, ARM_CLS_LDST, ARM_CLS_LDSTM, ARM_CLS_VFP, ARM_CLS_CP15
};

static inline enum ArmInsnClass arm_class_of(uint32_t insn)
{
    if ((insn >> 28) == 0xF) {
        if (insn == 0xF57FF01Fu) return ARM_CLS_EXCL;
        if ((insn & 0xFF70F000u) == 0xF550F000u || (insn & 0xFF70F010u) == 0xF750F000u)
            return ARM_CLS_PLD_NOP;
        return ARM_CLS_UNIMPL;
    }
    switch ((insn >> 25) & 7u) {
    case 0:
        if ((insn & 0x90u) == 0x90u) {
            if ((insn & 0x0F8000F0u) == 0x00000090u || (insn & 0x0F8000F0u) == 0x00800090u)
                return ARM_CLS_MULTIPLY;
            if ((insn & 0x0FB00FF0u) == 0x01000090u) return ARM_CLS_MISC;     /* SWP */
            if ((insn & 0x0F800FF0u) == 0x01800F90u || (insn & 0x0F900FFFu) == 0x01900F9Fu)
                return ARM_CLS_EXCL;
            if (insn & 0x60u) return ARM_CLS_LDST;                              /* LDRH.. */
            return ARM_CLS_UNIMPL;
        } else if ((insn & 0x0F900000u) == 0x01000000u) {                       /* misc space */
            uint32_t s;
            if (insn & 0x80u) return ARM_CLS_MULTIPLY;                          /* SMLAxy.. */
            s = (insn >> 4) & 7u;
            if (s == 0u || s == 1u) return ARM_CLS_MISC;                        /* MRS/MSR/CLZ */
            if (s == 5u) return ARM_CLS_MEDIA;                                  /* QADD.. */
            return ARM_CLS_UNIMPL;                                              /* BX/BLX/BKPT */
        }
        return ARM_CLS_DATAPROC;
    case 1:
        if ((insn & 0x0F900000u) == 0x03000000u) {
            if ((insn & 0x0FB00000u) == 0x03200000u) return ARM_CLS_MISC;
            return ARM_CLS_UNIMPL;
        }
        return ARM_CLS_DATAPROC;
    case 2: return ARM_CLS_LDST;
    case 3: return (insn & 0x10u) ? ARM_CLS_MEDIA : ARM_CLS_LDST;
    case 4: return ARM_CLS_LDSTM;
    case 5: return ARM_CLS_UNIMPL;                                              /* B / BL */
    case 6: return ARM_CLS_VFP;
    default:
        if (insn & (1u << 24)) return ARM_CLS_UNIMPL;                           /* SVC */
        if (((insn >> 8) & 0xFu) == 0xFu) return ARM_CLS_CP15;
        return ARM_CLS_VFP;
    }
}

/* ---- instruction-class dispatch ----
 * Executes one non-control-flow ARM instruction whose condition has already passed. B/BL/BLX/BX/SVC
 * and anything unclassified go to fab_unimplemented. With a constant insn, clang folds the switch
 * down to a single helper call. */
static inline void arm_exec_normal(CPUContext* c, uint32_t insn, uint32_t pc)
{
    switch (arm_class_of(insn)) {
    case ARM_CLS_EXCL:     arm_exec_excl(c, insn, pc); return;
    case ARM_CLS_PLD_NOP:  return;                                              /* PLD: hint */
    case ARM_CLS_DATAPROC: arm_exec_dataproc(c, insn, pc); return;
    case ARM_CLS_MULTIPLY: arm_exec_multiply(c, insn, pc); return;
    case ARM_CLS_MISC:     arm_exec_misc(c, insn, pc); return;
    case ARM_CLS_MEDIA:    arm_exec_media(c, insn, pc); return;
    case ARM_CLS_LDST:     arm_exec_ldst(c, insn, pc); return;
    case ARM_CLS_LDSTM:    arm_exec_ldstm(c, insn, pc); return;
    case ARM_CLS_VFP:      arm_exec_vfp(c, insn, pc); return;
    case ARM_CLS_CP15:     arm_exec_cp15(c, insn, pc); return;
    default:               fab_unimplemented(insn); return;                     /* ARM_CLS_UNIMPL */
    }
}
#ifdef __cplusplus
}
#endif
#endif
