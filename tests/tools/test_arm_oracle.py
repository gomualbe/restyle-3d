"""Differential oracle: arm_exec_normal (via the fabstyle_armtest DLL) vs unicorn (ARM1176).

Random valid instructions of four classes (dataproc, multiply, media, VFP arithmetic) plus
single/multiple loads and stores run on random state in both implementations; r0-r14, NZCVQ, GE,
s0-s31, FPSCR flags and scratch memory must match. unicorn (GPLv2) is an optional dev-only oracle.
"""
import ctypes
import random
import re
import struct
from pathlib import Path

import pytest

unicorn = pytest.importorskip("unicorn")
capstone = pytest.importorskip("capstone")
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UcError  # noqa: E402
from unicorn.arm_const import *  # noqa: E402,F401,F403

REPO = Path(__file__).resolve().parents[2]
DLL = REPO / "build" / "win-clang" / "fabstyle_armtest.dll"

CASES_PER_CLASS = 2000
SEED = 0xFAB57
CODE = 0x10000
SCRATCH = 0x08000000
U32 = ctypes.c_uint32


class CPUContext(ctypes.Structure):
    # mirrors include/fabstyle/cpu_context.h (CPUContext is 8-byte aligned in C: 4 bytes of padding)
    _fields_ = [
        ("r", U32 * 16), ("n", U32), ("z", U32), ("c", U32), ("v", U32), ("q", U32),
        ("ge", U32), ("thumb", U32), ("fpscr", U32), ("vfp", U32 * 32),
        ("excl_addr", U32), ("excl_valid", U32), ("tls", U32), ("_pad", U32),
    ]


@pytest.fixture(scope="module")
def dll():
    if not DLL.exists():
        pytest.skip("build/win-clang/fabstyle_armtest.dll not built")
    lib = ctypes.CDLL(str(DLL))
    lib.at_step.argtypes = [ctypes.POINTER(CPUContext), U32, ctypes.c_char_p, U32]
    lib.at_step.restype = None
    lib.at_scratch_size.restype = U32
    lib.at_ctx_size.restype = U32
    lib.at_last_unimplemented.restype = ctypes.c_int
    assert lib.at_ctx_size() == ctypes.sizeof(CPUContext) == 240
    assert CPUContext.vfp.offset == 96 and CPUContext.excl_addr.offset == 224
    assert CPUContext.tls.offset == 232 and CPUContext.fpscr.offset == 92
    return lib


# ------------------------------------------------------------------ unicorn side
def make_unicorn():
    uc = Uc(UC_ARCH_ARM, UC_MODE_ARM)
    uc.ctl_set_cpu_model(UC_CPU_ARM_1176)
    uc.mem_map(CODE, 0x1000)
    uc.mem_map(SCRATCH, 0x3000)
    # enable CP10/CP11 and VFP: privileged prologue
    prologue = [0xEE110F50,  # mrc p15,0,r0,c1,c0,2
                0xE380060F,  # orr r0,r0,#0xF00000
                0xEE010F50,  # mcr p15,0,r0,c1,c0,2
                0xE3A00101,  # mov r0,#0x40000000
                0xEEE80A10]  # vmsr fpexc,r0
    uc.mem_write(CODE, b"".join(struct.pack("<I", w) for w in prologue))
    uc.reg_write(UC_ARM_REG_CPSR, 0x13)
    uc.emu_start(CODE, CODE + 4 * len(prologue))
    return uc


S_REGS = [getattr(__import__("unicorn.arm_const", fromlist=["x"]), f"UC_ARM_REG_S{i}") for i in range(32)]
R_REGS = [UC_ARM_REG_R0 + i for i in range(13)] + [UC_ARM_REG_SP, UC_ARM_REG_LR]


def cpsr_of(st):
    return (st["n"] << 31 | st["z"] << 30 | st["c"] << 29 | st["v"] << 28 | st["q"] << 27
            | st["ge"] << 16 | 0x13)


def uc_run(uc, insn, st, mem):
    for i, reg in enumerate(R_REGS):
        uc.reg_write(reg, st["r"][i])
    for i in range(32):
        uc.reg_write(S_REGS[i], st["s"][i])
    uc.reg_write(UC_ARM_REG_FPSCR, st["fpscr"])
    uc.reg_write(UC_ARM_REG_CPSR, cpsr_of(st))
    uc.mem_write(SCRATCH, bytes(mem))
    uc.mem_write(CODE, struct.pack("<I", insn))
    uc.emu_start(CODE, CODE + 4, count=1)
    cpsr = uc.reg_read(UC_ARM_REG_CPSR)
    return {
        "r": [uc.reg_read(r) for r in R_REGS],
        "n": cpsr >> 31 & 1, "z": cpsr >> 30 & 1, "c": cpsr >> 29 & 1, "v": cpsr >> 28 & 1,
        "q": cpsr >> 27 & 1, "ge": cpsr >> 16 & 0xF,
        "s": [uc.reg_read(r) for r in S_REGS],
        "fpscr": uc.reg_read(UC_ARM_REG_FPSCR),
        "mem": bytes(uc.mem_read(SCRATCH, len(mem))),
        "pc": uc.reg_read(UC_ARM_REG_PC),
    }


# ------------------------------------------------------------------ our side
def our_run(dll, insn, st, mem):
    c = CPUContext()
    for i in range(15):
        c.r[i] = st["r"][i if i < 13 else i]
    c.n, c.z, c.c, c.v, c.q, c.ge = st["n"], st["z"], st["c"], st["v"], st["q"], st["ge"]
    c.fpscr = st["fpscr"]
    for i in range(32):
        c.vfp[i] = st["s"][i]
    buf = ctypes.create_string_buffer(bytes(mem), len(mem))
    dll.at_step(ctypes.byref(c), insn, buf, SCRATCH)
    return {
        "r": [c.r[i] for i in range(15)], "n": c.n, "z": c.z, "c": c.c, "v": c.v, "q": c.q,
        "ge": c.ge, "s": [c.vfp[i] for i in range(32)], "fpscr": c.fpscr,
        "mem": buf.raw, "unimpl": bool(dll.at_last_unimplemented()),
    }


# ------------------------------------------------------------------ random state
SPECIAL_F32 = [0x00000000, 0x80000000, 0x3F800000, 0xBF800000, 0x40000000, 0x7F800000, 0xFF800000,
               0x7FC00000, 0x7F800001, 0xFFC12345, 0x00000001, 0x007FFFFF, 0x80000001, 0x00800000,
               0x7F7FFFFF, 0x3F000000, 0x4B000000, 0xCF000000, 0x4F000000, 0x3EAAAAAB, 0x40490FDB]
SPECIAL_I32 = [0, 1, 0xFFFFFFFF, 0x7FFFFFFF, 0x80000000, 0x80000001, 0x0000FFFF, 0xFFFF0000,
               0x00010001, 0x7FFF7FFF, 0x80008000, 0x00FF00FF, 0xFF00FF00, 2, 0xFFFFFFFE, 31, 32, 33]


def rand_i32(rng):
    k = rng.random()
    if k < 0.35:
        return rng.choice(SPECIAL_I32)
    if k < 0.5:
        return rng.randrange(0, 0x40)
    return rng.getrandbits(32)


def rand_f32bits(rng):
    k = rng.random()
    if k < 0.45:
        return rng.choice(SPECIAL_F32)
    if k < 0.75:
        return rng.getrandbits(32)
    # moderate magnitude float
    return struct.unpack("<I", struct.pack("<f", rng.uniform(-100, 100)))[0]


def rand_state(rng):
    st = {"r": [rand_i32(rng) for _ in range(15)],
          "n": rng.getrandbits(1), "z": rng.getrandbits(1), "c": rng.getrandbits(1),
          "v": rng.getrandbits(1), "q": rng.getrandbits(1), "ge": rng.getrandbits(4)}
    s = [rand_f32bits(rng) for _ in range(32)]
    if rng.random() < 0.3:   # make some doubles special too
        for i in range(0, 32, 2):
            if rng.random() < 0.5:
                d = rng.choice([0.0, -0.0, 1.0, -1.5, 1e300, -1e300, 5e-324, float("inf"), float("nan"),
                                2.5, 1e-310, 123456789.125, 4294967296.0, -2147483649.0])
                s[i], s[i + 1] = struct.unpack("<II", struct.pack("<d", d))
    st["s"] = s
    st["fpscr"] = rng.choice([0, 0, 0, 1 << 24, 1 << 25, (1 << 24) | (1 << 25), 1 << 22, 2 << 22,
                              3 << 22, (3 << 22) | (1 << 24)]) | (rng.getrandbits(4) << 28)
    return st


# ------------------------------------------------------------------ instruction generators
def pick(rng, templates):
    value, mask = rng.choice(templates)
    return (value | (rng.getrandbits(32) & ~mask)) & 0xFFFFFFFF


def with_cond(rng, insn):
    return (insn & 0x0FFFFFFF) | (rng.randrange(0, 15) << 28)


DP_MN = {"and", "eor", "sub", "rsb", "add", "adc", "sbc", "rsc", "tst", "teq", "cmp", "cmn", "orr",
         "mov", "bic", "mvn", "lsl", "lsr", "asr", "ror", "rrx", "nop"}
MUL_MN = {"mul", "mla", "umull", "umlal", "smull", "smlal", "umaal", "smulbb", "smulbt", "smultb",
          "smultt", "smlabb", "smlabt", "smlatb", "smlatt", "smulwb", "smulwt", "smlawb", "smlawt",
          "smlalbb", "smlalbt", "smlaltb", "smlaltt"}
MEDIA_PREFIX = ("sadd", "ssub", "qadd", "qsub", "shadd", "shsub", "uadd", "usub", "uqadd", "uqsub",
                "uhadd", "uhsub", "sasx", "ssax", "qasx", "qsax", "shasx", "shsax", "uasx", "usax",
                "uqasx", "uqsax", "uhasx", "uhsax", "sel", "ssat", "usat", "rev", "sxt", "uxt",
                "pkh", "smlad", "smlsd", "smuad", "smusd", "smlald", "smlsld", "smmul", "smmla",
                "smmls", "usad8", "usada8", "qdadd", "qdsub", "qadd16", "qadd8")
VFP_ARITH = ("vadd", "vsub", "vmul", "vnmul", "vdiv", "vmla", "vmls", "vnmla", "vnmls", "vabs", "vneg",
             "vsqrt", "vcmp", "vcmpe", "vcvt", "vcvtr", "vmov")
LDST_MN = ("ldr", "str", "ldrb", "strb", "ldrh", "strh", "ldrsb", "ldrsh", "ldm", "stm", "swp",
           "vldr", "vstr", "vldm", "vstm", "vpush", "vpop")

def _parallel_templates():
    out = []
    for prefix in (1, 2, 3, 5, 6, 7):
        for op2 in (0, 1, 2, 3, 4, 7):
            out.append((0x06000F10 | prefix << 20 | op2 << 5, 0x0FF00FF0))
    return out


def _vfp_templates():
    out = []
    for g in (0x0, 0x1, 0x2, 0x3, 0x8):                      # mac family, mul, add/sub, div
        for sz in (0, 1):
            out.append((0x0E000A00 | g << 20 | sz << 8, 0x0FB00F10))
    for opc2 in (0x0, 0x1, 0x4, 0x5, 0x7, 0x8, 0xC, 0xD):   # extension space (fixed-point/imm are VFPv3)
        for sz in (0, 1):
            out.append((0x0EB00A00 | opc2 << 16 | sz << 8, 0x0FBF0F10))
    out.append((0x0E000A10, 0x0FE00F7F))                     # vmov Sn <-> Rt
    return out


CLASSES = {
    "dataproc": [(op << 21, 0x0DE00000) for op in range(16)],
    "multiply": [(0x00000090, 0x0FC000F0), (0x00800090, 0x0F8000F0), (0x00400090, 0x0FF000F0),
                 (0x01000080, 0x0F900090)],
    "media": _parallel_templates() + [
        (0x06800FB0, 0x0FF00FF0), (0x06A00010, 0x0FA00030),
        (0x06A00F30, 0x0FB00FF0), (0x06BF0F30, 0x0FFF0FF0), (0x06BF0FB0, 0x0FFF0FF0),
        (0x06FF0FB0, 0x0FFF0FF0), (0x06800070, 0x0F8003F0), (0x06800010, 0x0FF00030),
        (0x07000010, 0x0F800010), (0x07800010, 0x0FF000F0), (0x01000050, 0x0F900FF0)],
    "vfp": _vfp_templates(),
    "ldst": [(0x04000000, 0x0E000000), (0x004000B0, 0x0E4000B0), (0x08000000, 0x0E000000),
             (0x01000090, 0x0FB00FF0), (0x0D000A00, 0x0F200E00), (0x0C000A00, 0x0E000E00)],
}


def decode(md, insn):
    r = list(md.disasm(struct.pack("<I", insn), CODE))
    return r[0] if r else None


def uses_pc(d):
    read, write = d.regs_access()
    return capstone.arm.ARM_REG_PC in read or capstone.arm.ARM_REG_PC in write


def writes_pc(d):
    return capstone.arm.ARM_REG_PC in d.regs_access()[1]


BAD_VREG = re.compile(r"\b[dq](1[6-9]|2\d|3[01])\b|\bq\d")


def accept(cls, d):
    mn = d.mnemonic
    base = mn.split(".")[0]
    # strip a trailing condition code / s suffix tolerance: capstone keeps the cond in the mnemonic
    if d.cc != capstone.arm.ARM_CC_AL and d.cc != capstone.arm.ARM_CC_INVALID:
        base = base[:-2] if len(base) > 2 else base
    if writes_pc(d):
        return False
    if cls == "dataproc":
        # Discrepancy excluded: R15 as an operand of a register-shifted-register data-processing insn.
        # ARM ARM (DDI0100, ARMv6) says R15 reads as address+12 there (implemented, Task 5); unicorn
        # reads address+8 and ARMv7 declares it UNPREDICTABLE.
        w0 = int.from_bytes(bytes(d.bytes), "little")
        if (not (w0 >> 25) & 7 and (w0 >> 4) & 1
                and 15 in ((w0 >> 16) & 0xF, w0 & 0xF, (w0 >> 8) & 0xF)):
            return False
            return False
        # SBZ/SBO fields: tst/teq/cmp/cmn need S=1 and Rd=0, mov/mvn need Rn=0 (else UNPREDICTABLE)
        w = int.from_bytes(bytes(d.bytes), "little")
        op, s_bit = (w >> 21) & 0xF, (w >> 20) & 1
        if 8 <= op <= 11 and (not s_bit or (w >> 12) & 0xF):
            return False
        if op in (13, 15) and (w >> 16) & 0xF:
            return False
        b = base[:-1] if base.endswith("s") and base[:-1] in DP_MN else base
        return b in DP_MN and "nop" not in b
    if cls != "dataproc" and uses_pc(d):
        return False
    if cls == "multiply":
        b = base[:-1] if base.endswith("s") and base[:-1] in MUL_MN else base
        w = int.from_bytes(bytes(d.bytes), "little")
        # non-accumulating forms require SBZ Rn field (else UNPREDICTABLE / undefined in unicorn)
        if (b == "mul" or b.startswith(("smul",)) and not b.startswith("smull")) and (w >> 12) & 0xF:
            return False
        return b in MUL_MN
    if cls == "media":
        return base.startswith(MEDIA_PREFIX)
    if cls == "ldst":
        return accept_ldst(d)
    if cls == "vfp":
        if BAD_VREG.search(d.op_str) or "f16" in d.mnemonic or d.mnemonic.startswith(("vcvtb", "vcvtt")):
            return False
        if is_vfpv3_only(d):
            return False
        return base.startswith(VFP_ARITH)
    return False


def is_vfpv3_only(d):
    """Fixed-point VCVT and VMOV #imm exist only in VFPv3: ARM1176 (unicorn) raises undefined."""
    base = d.mnemonic.split(".")[0]
    return "#" in d.op_str and base.startswith(("vcvt", "vmov"))


def vldm_range_ok(w):
    """Register list must stay inside s0-s31 / d0-d15 (otherwise UNPREDICTABLE; unicorn faults)."""
    imm8, vd4, D, dbl = w & 0xFF, (w >> 12) & 0xF, (w >> 22) & 1, (w >> 8) & 1
    if dbl:
        return not D and imm8 % 2 == 0 and imm8 > 0 and vd4 + imm8 // 2 <= 16
    return imm8 > 0 and ((vd4 << 1) | D) + imm8 <= 32


def accept_ldst(d):
    """Only aligned, immediate-offset, architecturally predictable load/store forms (R10: unaligned
    LDR/STR/LDRH/STRH are 'plain unaligned' in our model and are excluded from the oracle)."""
    w = int.from_bytes(bytes(d.bytes), "little")
    base = d.mnemonic.split(".")[0]
    cond_stripped = base
    rn, rt = (w >> 16) & 0xF, (w >> 12) & 0xF
    p, u, wb_bit = (w >> 24) & 1, (w >> 23) & 1, (w >> 21) & 1
    wb = (not p) or wb_bit
    top = (w >> 25) & 7
    if not (cond_stripped.startswith(LDST_MN) or cond_stripped.startswith("pop")):
        return False
    if rn == 15 or uses_pc(d):
        return False
    if top == 2 or top == 3:                       # LDR/STR word/byte
        if top == 3 or (w >> 20) & 0x5 == 0x4 and False:
            return False                           # register offset
        if (w >> 24) & 1 == 0 and wb_bit:          # LDRT/STRT
            return False
        byte = (w >> 22) & 1
        if not byte and (w & 3):
            return False
        if wb and rn == rt:
            return False
    elif top == 0 and (w & 0x90) == 0x90:
        if (w & 0xF0) == 0x90 and ((w >> 20) & 0x1B) == 0x10:       # SWP / SWPB
            return rn != rt and rn != (w & 0xF) and (w & 0xF) != 15 and rt != 15
        if not (w >> 22) & 1:
            return False                           # register offset
        sh = (w >> 5) & 3
        if p == 0 and wb_bit:
            return False
        l = (w >> 20) & 1
        if (not l) and sh >= 2:                    # LDRD / STRD
            if rt & 1 or rt == 14 or (w & 3) or (wb and rn in (rt, rt + 1)):
                return False
            return False   # LDRD/STRD are Task 5 scope (hand-tested there); not generated here
        if sh == 1 and (w & 1):
            return False
        if sh == 3 and l and (w & 1):
            return False
        if wb and rn == rt:
            return False
    elif top == 4:                                 # LDM / STM
        if (w >> 22) & 1:
            return False
        lst = w & 0xFFFF
        if lst == 0 or lst & 0x8000:
            return False
        if wb and (lst >> rn) & 1:
            return False
    else:                                          # VFP
        if BAD_VREG.search(d.op_str):
            return False
        if not ((w >> 24) & 1 and not wb_bit) and not vldm_range_ok(w):
            return False
        if wb and rn == 15:
            return False
    return True


def ldst_setup(rng, st, insn):
    rn = (insn >> 16) & 0xF
    if rn < 15:
        st["r"][rn] = SCRATCH + 0x1400 + 4 * rng.randrange(0, 0x180)


def gen_class(cls, rng, md, n):
    out = []
    tries = 0
    tpls = CLASSES[cls]
    while len(out) < n:
        tries += 1
        assert tries < n * 400, f"generator for {cls} starved"
        insn = with_cond(rng, pick(rng, [tpls[len(out) % len(tpls)]]))
        d = decode(md, insn)
        if d is None or not accept(cls, d):
            continue
        out.append((insn, d))
    return out


# ------------------------------------------------------------------ comparison
def is_nan32(w):
    return (w & 0x7F800000) == 0x7F800000 and (w & 0x007FFFFF) != 0


def is_nan64(hi):
    return (hi & 0x7FF00000) == 0x7FF00000 and (hi & 0x000FFFFF) != 0   # approximate (hi word only)


def dest_kind(d):
    parts = d.mnemonic.split(".")
    return parts[1] if len(parts) > 1 else ""


def compare(insn, d, ours, ref):
    diffs = []
    for i in range(15):
        if ours["r"][i] != ref["r"][i]:
            diffs.append(f"r{i}: ours={ours['r'][i]:#010x} uc={ref['r'][i]:#010x}")
    for f in ("n", "z", "c", "v", "q", "ge"):
        if ours[f] != ref[f]:
            diffs.append(f"{f}: ours={ours[f]} uc={ref[f]}")
    if (ours["fpscr"] ^ ref["fpscr"]) & 0xF3C00000:
        diffs.append(f"fpscr: ours={ours['fpscr']:#010x} uc={ref['fpscr']:#010x}")
    kind = dest_kind(d)
    os_, rs = ours["s"], ref["s"]
    for i in range(32):
        a, b = os_[i], rs[i]
        if a == b:
            continue
        if kind == "f32" and is_nan32(a) and is_nan32(b):
            continue
        if kind == "f64":
            j = i & ~1
            ahi, bhi = os_[j + 1], rs[j + 1]
            if is_nan64(ahi) and is_nan64(bhi):
                continue
        diffs.append(f"s{i}: ours={a:#010x} uc={b:#010x}")
    if ours["mem"] != ref["mem"]:
        diffs.append("scratch memory differs")
    return diffs


# unicorn faults are tolerated ONLY for these families (ARM1176 is VFPv2; none are generated any more,
# the allowlist is a safety net that must stay empty in practice).
def fault_allowed(d):
    return is_vfpv3_only(d)


def run_class(dll, uc, cls, rng, md, n, ldst_setup=None):
    stats = {"cases": 0, "unimpl": 0, "uc_fault": 0}
    discrepancies, unimpl_list, fault_list = [], {}, {}
    disallowed_faults = []
    for insn, d in gen_class(cls, rng, md, n):
        st = rand_state(rng)
        mem = bytearray(rng.getrandbits(8) for _ in range(0x3000))
        if ldst_setup:
            ldst_setup(rng, st, insn)
        try:
            ref = uc_run(uc, insn, st, mem)
        except UcError as e:
            stats["uc_fault"] += 1
            if not fault_allowed(d):
                disallowed_faults.append(f"{insn:08x} {d.mnemonic} {d.op_str}: {e}")
            fault_list.setdefault(d.mnemonic, []).append(f"{insn:08x} {d.mnemonic} {d.op_str}: {e}")
            continue
        ours = our_run(dll, insn, st, mem)
        if ours["unimpl"]:
            stats["unimpl"] += 1
            unimpl_list.setdefault(d.mnemonic, []).append(f"{insn:08x} {d.mnemonic} {d.op_str}")
            continue
        stats["cases"] += 1
        diffs = compare(insn, d, ours, ref)
        if diffs:
            discrepancies.append(f"{insn:08x} {d.mnemonic} {d.op_str}\n    state={st['r'][:8]}... "
                                 f"flags={st['n']}{st['z']}{st['c']}{st['v']}{st['q']} ge={st['ge']:x} "
                                 f"fpscr={st['fpscr']:#x}\n    " + "\n    ".join(diffs))
    stats["bad_faults"] = disallowed_faults
    return stats, discrepancies, unimpl_list, fault_list


@pytest.fixture(scope="module")
def env(dll):
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    md.detail = True
    return dll, make_unicorn(), md


@pytest.mark.parametrize("cls", ["dataproc", "multiply", "media", "vfp", "ldst"])
def test_oracle_class(env, cls, capsys):
    dll, uc, md = env
    rng = random.Random(SEED ^ sum(map(ord, cls)))
    stats, disc, unimpl, faults = run_class(dll, uc, cls, rng, md, CASES_PER_CLASS,
                                                        ldst_setup if cls == "ldst" else None)
    with capsys.disabled():
        print(f"\n[oracle] {cls}: compared={stats['cases']} unimplemented={stats['unimpl']} "
              f"unicorn_faults={stats['uc_fault']} discrepancies={len(disc)}")
        for k, v in sorted(unimpl.items()):
            print(f"[oracle]   we-unimplemented {k}: {len(v)} e.g. {v[0]}")
        fam = {}
        for k, v in faults.items():     # unicorn/ARM1176 has no VFPv3 (fixed-point VCVT, VMOV #imm) etc.
            fam.setdefault(k.split(".")[0][:4] + (" #imm" if "#" in v[0].split(":")[0] else ""), []).extend(v)
        for k, v in sorted(fam.items()):
            print(f"[oracle]   unicorn-undefined {k}: {len(v)} e.g. {v[0][:90]}")
    assert not unimpl, f"generated encodings we do not implement: {unimpl}"
    assert not stats["bad_faults"], "unicorn faulted outside the allowlist:\n" + "\n".join(stats["bad_faults"][:5])
    assert stats["cases"] >= 1500 and stats["cases"] >= 0.9 * CASES_PER_CLASS, \
        f"only {stats['cases']} of {CASES_PER_CLASS} cases compared"
    assert not disc, f"{len(disc)} discrepancies, first:\n" + "\n".join(disc[:5])
