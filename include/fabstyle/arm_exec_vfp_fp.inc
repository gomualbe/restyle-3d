/*
 * Per-precision VFP arithmetic, included twice by arm_exec_vfp.h (not a standalone header).
 * Parameters: FP_SUF (f32/f64), FP_T (float/double), FP_U (uint32_t/uint64_t), FP_SIGN, FP_EXP,
 * FP_FRAC, FP_QUIET, FP_DNAN (bit patterns), FP_SQRT (sqrtf/sqrt).
 * All functions operate on raw bit patterns so NaN payloads and signed zeros are exact.
 */
#define VFP_CAT_(a, b) a##b
#define VFP_CAT(a, b) VFP_CAT_(a, b)
#define FN(name) VFP_CAT(vfp_##name##_, FP_SUF)

static inline FP_T FN(tof)(FP_U u) { FP_T f; memcpy(&f, &u, sizeof f); return f; }
static inline FP_U FN(tou)(FP_T f) { FP_U u; memcpy(&u, &f, sizeof u); return u; }
static inline int FN(isnan)(FP_U x) { return (x & ~(FP_U)FP_SIGN) > (FP_U)FP_EXP; }
static inline int FN(issnan)(FP_U x) { return FN(isnan)(x) && !(x & FP_QUIET); }

/* flush-to-zero of a denormal (FPSCR.FZ), sign preserved */
static inline FP_U FN(flush)(const CPUContext* c, FP_U x)
{
    if ((c->fpscr & VFP_FZ) && (x & FP_EXP) == 0 && (x & FP_FRAC)) return x & (FP_U)FP_SIGN;
    return x;
}

/* ARM FPProcessNaNs for two operands (at least one is a NaN). */
static inline FP_U FN(nan2)(const CPUContext* c, FP_U a, FP_U b)
{
    FP_U r;
    if (FN(issnan)(a)) r = a | FP_QUIET;
    else if (FN(issnan)(b)) r = b | FP_QUIET;
    else if (FN(isnan)(a)) r = a;
    else r = b;
    return (c->fpscr & VFP_DN) ? (FP_U)FP_DNAN : r;
}

/* op: 0 add, 1 sub, 2 mul, 3 div, 4 sqrt. rmode 0 = host default (round to nearest). */
static inline FP_T FN(raw)(int op, FP_T a, FP_T b, uint32_t rmode)
{
    if (rmode == 0) {
        switch (op) {
        case 0: return a + b;
        case 1: return a - b;
        case 2: return a * b;
        case 3: return a / b;
        default: return FP_SQRT(a);
        }
    } else {
        int old = fegetround();
        volatile FP_T va = a, vb = b, vr;
        fesetround(vfp_fe_mode(rmode));
        switch (op) {
        case 0: vr = va + vb; break;
        case 1: vr = va - vb; break;
        case 2: vr = va * vb; break;
        case 3: vr = va / vb; break;
        default: vr = FP_SQRT(va); break;
        }
        fesetround(old);
        return vr;
    }
}

static inline FP_U FN(binop)(const CPUContext* c, int op, FP_U a, FP_U b)
{
    FP_U r;
    if (FN(isnan)(a) || FN(isnan)(b)) return FN(nan2)(c, a, b);
    a = FN(flush)(c, a);
    b = FN(flush)(c, b);
    r = FN(tou)(FN(raw)(op, FN(tof)(a), FN(tof)(b), (c->fpscr >> 22) & 3u));
    if (FN(isnan)(r)) return FP_DNAN;
    return FN(flush)(c, r);
}

static inline FP_U FN(sqrt)(const CPUContext* c, FP_U a)
{
    return FN(binop)(c, 4, a, a);
}

/* kind: 0 VMLA, 1 VMLS, 2 VNMLS, 3 VNMLA, 4 VMUL, 5 VNMUL, 6 VADD, 7 VSUB, 8 VDIV */
static inline FP_U FN(arith)(const CPUContext* c, int kind, FP_U d, FP_U n, FP_U m)
{
    switch (kind) {
    case 4: return FN(binop)(c, 2, n, m);
    case 5: return FN(binop)(c, 2, n, m) ^ (FP_U)FP_SIGN;
    case 6: return FN(binop)(c, 0, n, m);
    case 7: return FN(binop)(c, 1, n, m);
    case 8: return FN(binop)(c, 3, n, m);
    default: {
        FP_U p = FN(binop)(c, 2, n, m);
        if (kind == 1 || kind == 3) p ^= (FP_U)FP_SIGN;
        if (kind == 2 || kind == 3) d ^= (FP_U)FP_SIGN;
        return FN(binop)(c, 0, d, p);
    }
    }
}

/* VCMP flags as the NZCV nibble. */
static inline uint32_t FN(cmp)(const CPUContext* c, FP_U a, FP_U b)
{
    FP_T fa, fb;
    if (FN(isnan)(a) || FN(isnan)(b)) return 0x3u;
    fa = FN(tof)(FN(flush)(c, a));
    fb = FN(tof)(FN(flush)(c, b));
    if (fa < fb) return 0x8u;
    if (fa == fb) return 0x6u;
    return 0x2u;
}

#undef FN
#undef VFP_CAT
#undef VFP_CAT_
