#ifndef FABSTYLE_ARM_EXEC_VFP_H
#define FABSTYLE_ARM_EXEC_VFP_H
/*
 * VFPv2 (ARM11 VFP11) semantics, scalar only. Included by arm_exec.h; pure C11.
 *
 * Supported: VLDR/VSTR/VLDM/VSTM/VPUSH/VPOP, VMOV (core<->single, core pair<->double/two singles,
 * core<->32-bit scalar lane, immediate, register), VMRS/VMSR, VADD/VSUB/VMUL/VNMUL/VDIV/VMLA/VMLS/
 * VNMLA/VNMLS, VABS/VNEG/VSQRT, VCMP/VCMPE, VCVT (f32<->f64, int<->float, single fixed-point).
 * FPSCR: RMode (23:22), FZ (24), DN (25) are honoured. NOT implemented: cumulative exception flags
 * (FPSCR[7,4:0]) and trapped exceptions (games do not read them); short vectors (LEN != 0 ->
 * fab_unimplemented); D16-D31; double-precision fixed-point VCVT.
 *
 * Rounding/FZ: native host operations under a mirrored MXCSR (arm_fpenv_sync). DN is applied in software.
 */
#include <stdint.h>
#include <string.h>
#include <math.h>
#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#else
#error "arm_fpenv_sync: host not supported yet"
#endif
#include "fabstyle/cpu_context.h"
#include "fabstyle/mem.h"

/* native ops must honour the dynamic rounding mode (never build with fast-math) */
#pragma STDC FENV_ACCESS ON

#ifdef __cplusplus
extern "C" {
#endif

void fab_unimplemented(uint32_t insn);

#define VFP_FZ (1u << 24)
#define VFP_DN (1u << 25)

/*
 * Host FP environment mirroring. VFP arithmetic runs as plain native operations, so the host SSE
 * control register must mirror FPSCR: rounding control from FPSCR.RMode (ARM RN/RP/RM/RZ = 0/1/2/3
 * -> x86 RC 00/10/01/11), FTZ+DAZ iff FPSCR.FZ, all exceptions masked, status flags cleared.
 * Contract: the runtime calls arm_fpenv_sync(ctx) at guest thread entry (and VMSR does it after every
 * FPSCR write); HLE/host code that runs between guest instructions must save and restore the host
 * MXCSR around itself (Plan 2). Tininess follows x86 rules under FTZ (accepted difference).
 */
static inline void arm_fpenv_sync(const CPUContext* c)
{
    static const unsigned rc_of_rmode[4] = { 0u, 2u, 1u, 3u };
    unsigned csr = 0x1F80u | (rc_of_rmode[(c->fpscr >> 22) & 3u] << 13);
    if (c->fpscr & VFP_FZ) csr |= 0x8000u | 0x0040u;     /* FTZ | DAZ */
    _mm_setcsr(csr);
}

/* ---- per-precision arithmetic (see arm_exec_vfp_fp.inc) ---- */
#define FP_SUF f32
#define FP_T float
#define FP_U uint32_t
#define FP_SIGN 0x80000000u
#define FP_EXP 0x7F800000u
#define FP_FRAC 0x007FFFFFu
#define FP_QUIET 0x00400000u
#define FP_DNAN 0x7FC00000u
#define FP_SQRT sqrtf
#include "fabstyle/arm_exec_vfp_fp.inc"
#undef FP_SUF
#undef FP_T
#undef FP_U
#undef FP_SIGN
#undef FP_EXP
#undef FP_FRAC
#undef FP_QUIET
#undef FP_DNAN
#undef FP_SQRT

#define FP_SUF f64
#define FP_T double
#define FP_U uint64_t
#define FP_SIGN 0x8000000000000000ull
#define FP_EXP 0x7FF0000000000000ull
#define FP_FRAC 0x000FFFFFFFFFFFFFull
#define FP_QUIET 0x0008000000000000ull
#define FP_DNAN 0x7FF8000000000000ull
#define FP_SQRT sqrt
#include "fabstyle/arm_exec_vfp_fp.inc"
#undef FP_SUF
#undef FP_T
#undef FP_U
#undef FP_SIGN
#undef FP_EXP
#undef FP_FRAC
#undef FP_QUIET
#undef FP_DNAN
#undef FP_SQRT

/* ---- conversions ---- */

/* Round x to an integral double. rmode: 0 nearest-even, 1 +inf, 2 -inf, 3 zero. Host independent. */
static inline double vfp_round_dbl(double x, uint32_t rmode)
{
    double f, d;
    switch (rmode & 3u) {
    case 1:  return ceil(x);
    case 2:  return floor(x);
    case 3:  return trunc(x);
    default:
        f = floor(x);
        d = x - f;
        if (d < 0.5) return f;
        if (d > 0.5) return f + 1.0;
        return (fmod(f, 2.0) == 0.0) ? f : f + 1.0;
    }
}

/* float/double (as double) -> 32-bit integer with ARM saturation; NaN -> 0 */
static inline uint32_t vfp_dbl_to_int(double x, uint32_t rmode, int is_signed)
{
    double r;
    if (x != x) return 0;
    r = vfp_round_dbl(x, rmode);
    if (is_signed) {
        if (r >= 2147483648.0) return 0x7FFFFFFFu;
        if (r <= -2147483648.0) return 0x80000000u;
        return (uint32_t)(int32_t)r;
    }
    if (r >= 4294967296.0) return 0xFFFFFFFFu;
    if (r <= 0.0) return 0u;
    return (uint32_t)r;
}

/* float -> fixed-point (round toward zero, saturating); size 16 or 32; result sign/zero extended */
static inline uint32_t vfp_dbl_to_fixed(double x, uint32_t size, uint32_t fbits, int is_signed)
{
    double r;
    double lo, hi;
    if (x != x) return 0;
    r = trunc(ldexp(x, (int)fbits));
    if (is_signed) {
        hi = ldexp(1.0, (int)size - 1) - 1.0;
        lo = -ldexp(1.0, (int)size - 1);
        if (r > hi) r = hi;
        if (r < lo) r = lo;
        return (uint32_t)(int32_t)r;
    }
    hi = ldexp(1.0, (int)size) - 1.0;
    if (r > hi) r = hi;
    if (r < 0.0) r = 0.0;
    return (uint32_t)r;
}

/* integer -> float (host rounding mode mirrors FPSCR, see arm_fpenv_sync) */
static inline float vfp_i64_to_f32(const CPUContext* c, int64_t v)
{
    (void)c;
    return (float)v;
}

/* double -> float: NaN handling per ARM, rounding and FZ via the host environment; returns bits */
static inline uint32_t vfp_f64_to_f32(const CPUContext* c, uint64_t a)
{
    float fr;
    if (vfp_isnan_f64(a)) {
        if (c->fpscr & VFP_DN) return 0x7FC00000u;
        fr = (float)vfp_tof_f64(a);
        return vfp_tou_f32(fr) | 0x00400000u;
    }
    fr = (float)vfp_tof_f64(a);
    return vfp_tou_f32(fr);
}

static inline uint64_t vfp_f32_to_f64(const CPUContext* c, uint32_t a)
{
    if (vfp_isnan_f32(a)) {
        if (c->fpscr & VFP_DN) return 0x7FF8000000000000ull;
        return vfp_tou_f64((double)vfp_tof_f32(a)) | 0x0008000000000000ull;
    }
    return vfp_tou_f64((double)vfp_tof_f32(a));
}

/* ---- decode helpers ---- */
/* (cond)1110 xxxx ... CDP-style data processing */
static inline void vfp_dp(CPUContext* c, uint32_t insn)
{
    uint32_t dbl = (insn >> 8) & 1u;
    uint32_t D = (insn >> 22) & 1u, N = (insn >> 7) & 1u, M = (insn >> 5) & 1u;
    uint32_t Vd = (insn >> 12) & 0xFu, Vn = (insn >> 16) & 0xFu, Vm = insn & 0xFu;
    uint32_t s = (insn >> 6) & 1u;
    uint32_t group = (insn >> 20) & 0xBu;
    uint32_t sd = (Vd << 1) | D, sn = (Vn << 1) | N, sm = (Vm << 1) | M;
    int kind;

    if (group == 0xBu) {
        uint32_t opc2 = (insn >> 16) & 0xFu, ns = (insn >> 6) & 3u;
        if ((insn & 0xF0u) == 0) {                          /* VMOV immediate */
            uint32_t imm8 = (opc2 << 4) | (insn & 0xFu), b = (imm8 >> 6) & 1u;
            if (((c->fpscr >> 16) & 7u)) { fab_unimplemented(insn); return; }
            if (dbl) {
                if (D) { fab_unimplemented(insn); return; }
                c->vfp.u64[Vd] = ((uint64_t)(imm8 >> 7) << 63) | ((uint64_t)(b ? 0u : 1u) << 62)
                               | ((uint64_t)(b ? 0xFFu : 0u) << 54) | ((uint64_t)(imm8 & 0x3Fu) << 48);
            } else {
                c->vfp.u32[sd] = ((imm8 >> 7) << 31) | ((b ? 0u : 1u) << 30) | ((b ? 0x1Fu : 0u) << 25)
                               | ((imm8 & 0x3Fu) << 19);
            }
            return;
        }
        if (opc2 == 4u || opc2 == 5u) {                      /* VCMP / VCMPE (always scalar) */
            uint32_t flags;
            if (!s) { fab_unimplemented(insn); return; }
            if (dbl) {
                uint64_t a, b2;
                if (D || M) { fab_unimplemented(insn); return; }
                a = c->vfp.u64[Vd];
                b2 = (opc2 == 5u) ? 0u : c->vfp.u64[Vm];
                flags = vfp_cmp_f64(c, a, b2);
            } else {
                uint32_t a = c->vfp.u32[sd], b2 = (opc2 == 5u) ? 0u : c->vfp.u32[sm];
                flags = vfp_cmp_f32(c, a, b2);
            }
            c->fpscr = (c->fpscr & 0x0FFFFFFFu) | (flags << 28);
            return;
        }
        if (((c->fpscr >> 16) & 7u)) { fab_unimplemented(insn); return; }   /* short vectors */
        if (opc2 == 0u && ns == 1u) {                        /* VMOV register */
            if (dbl) { if (D || M) goto bad; c->vfp.u64[Vd] = c->vfp.u64[Vm]; }
            else c->vfp.u32[sd] = c->vfp.u32[sm];
            return;
        }
        if (opc2 == 0u && ns == 3u) {                        /* VABS */
            if (dbl) { if (D || M) goto bad; c->vfp.u64[Vd] = c->vfp.u64[Vm] & 0x7FFFFFFFFFFFFFFFull; }
            else c->vfp.u32[sd] = c->vfp.u32[sm] & 0x7FFFFFFFu;
            return;
        }
        if (opc2 == 1u && ns == 1u) {                        /* VNEG */
            if (dbl) { if (D || M) goto bad; c->vfp.u64[Vd] = c->vfp.u64[Vm] ^ 0x8000000000000000ull; }
            else c->vfp.u32[sd] = c->vfp.u32[sm] ^ 0x80000000u;
            return;
        }
        if (opc2 == 1u && ns == 3u) {                        /* VSQRT */
            if (dbl) { if (D || M) goto bad; c->vfp.u64[Vd] = vfp_sqrt_f64(c, c->vfp.u64[Vm]); }
            else c->vfp.u32[sd] = vfp_sqrt_f32(c, c->vfp.u32[sm]);
            return;
        }
        if (opc2 == 7u && ns == 3u) {                        /* VCVT f32 <-> f64 */
            if (dbl) {                                       /* f64 -> f32: Sd = cvt(Dm) */
                if (M) goto bad;
                c->vfp.u32[sd] = vfp_f64_to_f32(c, c->vfp.u64[Vm]);
            } else {                                         /* f32 -> f64: Dd = cvt(Sm) */
                if (D) goto bad;
                c->vfp.u64[Vd] = vfp_f32_to_f64(c, c->vfp.u32[sm]);
            }
            return;
        }
        if (opc2 == 8u && s) {                               /* VCVT int -> float; N = signed */
            uint32_t iv = c->vfp.u32[sm];
            int64_t v = N ? (int64_t)(int32_t)iv : (int64_t)iv;
            if (dbl) { if (D) goto bad; c->vfp.d[Vd] = (double)v; }
            else c->vfp.s[sd] = vfp_i64_to_f32(c, v);
            return;
        }
        if ((opc2 == 0xCu || opc2 == 0xDu) && s) {           /* VCVT float -> int; N: 1 = round to zero */
            uint32_t rm = N ? 3u : ((c->fpscr >> 22) & 3u);
            double x;
            if (dbl) {
                if (M) goto bad;
                x = c->vfp.d[Vm];
                if ((c->fpscr & VFP_FZ) && vfp_flush_f64(c, c->vfp.u64[Vm]) != c->vfp.u64[Vm]) x = 0.0;
            } else {
                x = (double)c->vfp.s[sm];
                if ((c->fpscr & VFP_FZ) && vfp_flush_f32(c, c->vfp.u32[sm]) != c->vfp.u32[sm]) x = 0.0;
            }
            c->vfp.u32[sd] = vfp_dbl_to_int(x, rm, (int)(opc2 & 1u));
            return;
        }
        if ((opc2 == 0xAu || opc2 == 0xBu || opc2 == 0xEu || opc2 == 0xFu) && s && !dbl) {
            /* fixed-point VCVT (single precision, in place): imm4:i = size - fbits */
            uint32_t size = N ? 32u : 16u;
            uint32_t imm = ((insn & 0xFu) << 1) | M;
            uint32_t fbits, is_signed = !(opc2 & 1u);
            if (imm > size) goto bad;
            fbits = size - imm;
            if (opc2 >= 0xEu) {                              /* float -> fixed */
                double x = (double)c->vfp.s[sd];
                if ((c->fpscr & VFP_FZ) && vfp_flush_f32(c, c->vfp.u32[sd]) != c->vfp.u32[sd]) x = 0.0;
                c->vfp.u32[sd] = vfp_dbl_to_fixed(x, size, fbits, (int)is_signed);
            } else {                                         /* fixed -> float */
                uint32_t raw = c->vfp.u32[sd];
                int64_t v;
                if (size == 16u) v = is_signed ? (int64_t)(int16_t)raw : (int64_t)(raw & 0xFFFFu);
                else v = is_signed ? (int64_t)(int32_t)raw : (int64_t)raw;
                c->vfp.s[sd] = vfp_i64_to_f32(c, v) * (float)ldexp(1.0, -(int)fbits);
            }
            return;
        }
        goto bad;
    }

    if (((c->fpscr >> 16) & 7u)) goto bad;                  /* short vectors */
    switch (group) {
    case 0x0: kind = s ? 1 : 0; break;
    case 0x1: kind = s ? 3 : 2; break;
    case 0x2: kind = s ? 5 : 4; break;
    case 0x3: kind = s ? 7 : 6; break;
    case 0x8: if (s) goto bad; kind = 8; break;
    default:  goto bad;
    }
    if (dbl) {
        if (D || N || M) goto bad;
        c->vfp.u64[Vd] = vfp_arith_f64(c, kind, c->vfp.u64[Vd], c->vfp.u64[Vn], c->vfp.u64[Vm]);
    } else {
        c->vfp.u32[sd] = vfp_arith_f32(c, kind, c->vfp.u32[sd], c->vfp.u32[sn], c->vfp.u32[sm]);
    }
    return;
bad:
    fab_unimplemented(insn);
}

/* (cond)1110 xxx x ... 1 : register transfers (MRC/MCR form) */
static inline void vfp_xfer(CPUContext* c, uint32_t insn)
{
    uint32_t cp = (insn >> 8) & 0xFu, l = (insn >> 20) & 1u;
    uint32_t rt = (insn >> 12) & 0xFu, vn4 = (insn >> 16) & 0xFu, N = (insn >> 7) & 1u;

    if (cp == 10u) {
        uint32_t opc = (insn >> 21) & 7u;
        if ((insn & 0x6Fu) != 0) { fab_unimplemented(insn); return; }
        if (opc == 0u) {                                    /* VMOV Sn <-> Rt */
            uint32_t sn = (vn4 << 1) | N;
            if (rt == 15u) { fab_unimplemented(insn); return; }
            if (l) c->r[rt] = c->vfp.u32[sn];
            else c->vfp.u32[sn] = c->r[rt];
            return;
        }
        if (opc == 7u && N == 0u) {                         /* VMRS / VMSR */
            if (l) {
                uint32_t v;
                switch (vn4) {
                case 1:
                    if (rt == 15u) {
                        /* APSR_nzcv <- FPSCR[31:28] */
                        c->n = (c->fpscr >> 31) & 1u; c->z = (c->fpscr >> 30) & 1u;
                        c->c = (c->fpscr >> 29) & 1u; c->v = (c->fpscr >> 28) & 1u;
                        return;
                    }
                    v = c->fpscr; break;
                case 0:  v = 0x410120B5u; break;            /* FPSID (ARM1176 VFP11) */
                case 8:  v = 0x40000000u; break;            /* FPEXC: EN */
                default: fab_unimplemented(insn); return;
                }
                if (rt == 15u) { fab_unimplemented(insn); return; }
                c->r[rt] = v;
            } else {
                if (rt == 15u) { fab_unimplemented(insn); return; }
                if (vn4 == 1u) { c->fpscr = c->r[rt]; arm_fpenv_sync(c); }
                else if (vn4 != 0u && vn4 != 8u) fab_unimplemented(insn);
            }
            return;
        }
        fab_unimplemented(insn);
        return;
    }
    /* cp 11: VMOV between a core register and a 32-bit scalar lane of Dn */
    if ((insn & 0x00C0006Fu) != 0u || N || rt == 15u) { fab_unimplemented(insn); return; }
    {
        uint32_t idx = (vn4 << 1) | ((insn >> 21) & 1u);
        if (l) c->r[rt] = c->vfp.u32[idx];
        else c->vfp.u32[idx] = c->r[rt];
    }
}

/* (cond)110x ... : VLDR/VSTR/VLDM/VSTM/VPUSH/VPOP and 64-bit core transfers */
static inline void vfp_ldst(CPUContext* c, uint32_t insn, uint32_t pc)
{
    uint32_t p = (insn >> 24) & 1u, u = (insn >> 23) & 1u, D = (insn >> 22) & 1u;
    uint32_t w = (insn >> 21) & 1u, l = (insn >> 20) & 1u;
    uint32_t rn = (insn >> 16) & 0xFu, vd4 = (insn >> 12) & 0xFu;
    uint32_t imm8 = insn & 0xFFu, dbl = (insn >> 8) & 1u;
    uint32_t base, addr, first, n, i;

    if (((insn >> 21) & 0x7Fu) == 0x62u) {                  /* VMOV core pair <-> double / two singles */
        uint32_t rt = (insn >> 12) & 0xFu, rt2 = (insn >> 16) & 0xFu;
        uint32_t M = (insn >> 5) & 1u, vm4 = insn & 0xFu;
        if (rt == 15u || rt2 == 15u || (l && rt == rt2)) { fab_unimplemented(insn); return; }
        if (dbl) {
            if (M) { fab_unimplemented(insn); return; }
            if (l) { c->r[rt] = c->vfp.u32[2u * vm4]; c->r[rt2] = c->vfp.u32[2u * vm4 + 1u]; }
            else { c->vfp.u32[2u * vm4] = c->r[rt]; c->vfp.u32[2u * vm4 + 1u] = c->r[rt2]; }
        } else {
            uint32_t sm = (vm4 << 1) | M;
            if (sm == 31u) { fab_unimplemented(insn); return; }
            if (l) { c->r[rt] = c->vfp.u32[sm]; c->r[rt2] = c->vfp.u32[sm + 1u]; }
            else { c->vfp.u32[sm] = c->r[rt]; c->vfp.u32[sm + 1u] = c->r[rt2]; }
        }
        return;
    }

    base = (rn == 15u) ? (pc & ~3u) : c->r[rn];
    if (p && !w) {                                          /* VLDR / VSTR */
        addr = u ? base + imm8 * 4u : base - imm8 * 4u;
        if (dbl) {
            if (D) { fab_unimplemented(insn); return; }
            if (l) c->vfp.u64[vd4] = MEM_READ64(addr);
            else MEM_WRITE64(addr, c->vfp.u64[vd4]);
        } else {
            first = (vd4 << 1) | D;
            if (l) c->vfp.u32[first] = MEM_READ32(addr);
            else MEM_WRITE32(addr, c->vfp.u32[first]);
        }
        return;
    }
    if (!((!p && u) || (p && !u && w))) { fab_unimplemented(insn); return; }
    if (rn == 15u && w) { fab_unimplemented(insn); return; }
    if (dbl) {
        if (D || (imm8 & 1u)) { fab_unimplemented(insn); return; }   /* FLDMX/FSTMX unsupported */
        n = imm8 >> 1;
        first = vd4;
        if (n == 0u || first + n > 16u) { fab_unimplemented(insn); return; }
    } else {
        n = imm8;
        first = (vd4 << 1) | D;
        if (n == 0u || first + n > 32u) { fab_unimplemented(insn); return; }
    }
    addr = u ? base : base - imm8 * 4u;
    for (i = 0; i < n; i++) {
        if (dbl) {
            if (l) c->vfp.u64[first + i] = MEM_READ64(addr);
            else MEM_WRITE64(addr, c->vfp.u64[first + i]);
            addr += 8u;
        } else {
            if (l) c->vfp.u32[first + i] = MEM_READ32(addr);
            else MEM_WRITE32(addr, c->vfp.u32[first + i]);
            addr += 4u;
        }
    }
    if (w) c->r[rn] = u ? base + imm8 * 4u : base - imm8 * 4u;
}

static inline void arm_exec_vfp(CPUContext* c, uint32_t insn, uint32_t pc)
{
    uint32_t cp = (insn >> 8) & 0xFu;
    if (cp != 10u && cp != 11u) { fab_unimplemented(insn); return; }
    switch ((insn >> 24) & 0xFu) {
    case 0xE:
        if (insn & 0x10u) vfp_xfer(c, insn);
        else vfp_dp(c, insn);
        return;
    case 0xC: case 0xD:
        vfp_ldst(c, insn, pc);
        return;
    default:
        fab_unimplemented(insn);
    }
}

#ifdef __cplusplus
}
#endif
#endif
