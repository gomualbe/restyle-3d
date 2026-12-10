"""Instruction classification for ARMv6K (ARM state) words."""
from dataclasses import dataclass
from typing import Optional

from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM

_CS = Cs(CS_ARCH_ARM, CS_MODE_ARM)


@dataclass
class Insn:
    addr: int
    word: int
    cond: int
    kind: str
    target: Optional[int] = None
    reads_pc: bool = False


def decodes(insn: int) -> bool:
    """True if capstone accepts the 32-bit word as an ARM instruction."""
    return len(list(_CS.disasm(insn.to_bytes(4, "little"), 0))) == 1


def branch_imm(addr: int, insn: int) -> tuple:
    """Decode B/BL/BLX(imm). Returns (kind, target) or None."""
    insn &= 0xFFFFFFFF
    cond = (insn >> 28) & 0xF
    if ((insn >> 25) & 0x7) != 0b101:
        return None
    imm24 = insn & 0xFFFFFF
    if imm24 & 0x800000:
        imm24 -= 1 << 24
    offset = imm24 << 2
    base = (addr + 8 + offset) & 0xFFFFFFFF
    if cond != 0xF:
        return ("bl" if (insn >> 24) & 1 else "b", base)
    h = (insn >> 24) & 1
    return ("blx_imm", ((base + (h << 1)) | 1) & 0xFFFFFFFF)


def pc_write_kind(insn: int):
    """Classify words that may write PC (BX/BLX reg, dataproc Rd=15, LDR/LDM to PC)."""
    insn &= 0xFFFFFFFF
    if (insn & 0x0FFFFFF0) == 0x012FFF10:
        return "ret" if (insn & 0xF) == 14 else "bx"
    if (insn & 0x0FFFFFF0) == 0x012FFF30:
        return "blx_reg"
    if ((insn >> 26) & 0x3) == 0b00 and ((insn >> 12) & 0xF) == 15:
        opcode = (insn >> 21) & 0xF
        if opcode not in (8, 9, 10, 11):  # TST/TEQ/CMP/CMN never write PC
            if opcode == 13 and ((insn >> 25) & 1) == 0 \
                    and ((insn >> 4) & 0xFF) == 0 and (insn & 0xF) == 14:
                return "ret"  # mov pc, lr
            return "dp_pc"
    if ((insn >> 26) & 0x3) == 0b01 and ((insn >> 20) & 1) == 1 \
            and ((insn >> 12) & 0xF) == 15:
        P = (insn >> 24) & 1
        U = (insn >> 23) & 1
        I = (insn >> 25) & 1
        Rn = (insn >> 16) & 0xF
        if P == 0 and U == 1 and I == 0 and Rn == 13:
            return "ret"  # ldr pc, [sp], #imm (frame pop + return)
        return "ldr_pc"
    if ((insn >> 25) & 0x7) == 0b100 and ((insn >> 20) & 1) == 1 \
            and ((insn >> 15) & 1) == 1:
        Rn = (insn >> 16) & 0xF
        W = (insn >> 21) & 1
        U = (insn >> 23) & 1
        P = (insn >> 24) & 1
        if Rn == 13 and W == 1 and U == 1 and P == 0:
            return "ret"  # ldmia sp!, {..., pc}
        return "ldm_pc"
    return None


def reads_pc(insn: int) -> bool:
    """True if the word reads R15 as an operand (dataproc / ldst / ldm)."""
    insn &= 0xFFFFFFFF
    if (insn & 0x0FFFFFF0) in (0x012FFF10, 0x012FFF30):  # BX / BLX reg
        return False
    top2 = (insn >> 26) & 0b11
    b25 = (insn >> 25) & 1
    rn = (insn >> 16) & 0xF
    if top2 == 0b00:
        if rn == 15:
            return True
        if b25 == 0 and (insn & 0xF) == 15:
            return True
        if b25 == 0 and ((insn >> 4) & 1) == 1 and ((insn >> 8) & 0xF) == 15:
            return True
        return False
    if top2 == 0b01:
        return rn == 15 or (b25 == 1 and (insn & 0xF) == 15)
    if ((insn >> 25) & 0b111) == 0b100:
        return rn == 15
    return False


def classify(addr: int, insn: int) -> Insn:
    """Classify the ARM word `insn` located at `addr`."""
    cond = (insn >> 28) & 0xF
    rp = reads_pc(insn)
    if (insn & 0x0FF000F0) == 0x07F000F0 or not decodes(insn):  # UDF or invalid
        return Insn(addr, insn, cond, "undef", None, False)
    kind = "normal"
    target = None
    r = branch_imm(addr, insn)
    if cond == 0xF:
        if r is not None and r[0] == "blx_imm":
            kind, target = "blx_imm", r[1]
        elif (insn >> 24) & 0xF == 0b1111:
            kind = "svc"
    else:
        if r is not None:
            kind, target = r
        elif (insn >> 24) & 0xF == 0b1111:
            kind = "svc"
        else:
            p = pc_write_kind(insn)
            if p is not None:
                kind = p
    return Insn(addr, insn, cond, kind, target, rp)


BLOCK_END = {"b", "bl", "blx_imm", "blx_reg", "bx", "ret", "dp_pc", "ldr_pc", "ldm_pc",
             "svc", "undef"}
COMPUTED_CALL_KINDS = ("dp_pc", "ldr_pc", "bx")


def _ror(v: int, n: int) -> int:
    return ((v >> n) | (v << (32 - n))) & 0xFFFFFFFF if n else v


def is_lr_setter(s: int, w: int, want: int) -> bool:
    """True if word w at s, unconditional, sets LR to `want` (add lr,pc,#imm / mov lr,pc)."""
    if (w >> 28) != 14:
        return False
    if (w & 0x0FFFF000) == 0x028FE000:  # ADD LR, PC, #imm
        return ((s + 8 + _ror(w & 0xFF, 2 * ((w >> 8) & 0xF))) & 0xFFFFFFFF) == want
    if (w & 0x0FFFFFFF) == 0x01A0E00F:  # MOV LR, PC
        return ((s + 8) & 0xFFFFFFFF) == want
    return False


def may_write_lr(w: int) -> bool:
    """Conservative: False only when the word provably does not write R14."""
    w &= 0xFFFFFFFF
    if (w >> 28) == 15:
        return True
    if (w & 0x90) == 0x90 and ((w >> 25) & 7) == 0:
        return True
    t = (w >> 26) & 3
    if t == 0:
        opcode = (w >> 21) & 0xF
        s_bit = (w >> 20) & 1
        if 8 <= opcode <= 11:
            # S=1 compares never write Rd; S=0 is the misc space (MRS etc.) and may
            return s_bit == 0 and ((w >> 12) & 0xF) == 14
        return ((w >> 12) & 0xF) == 14
    if t == 1:
        return ((w >> 20) & 1) == 1 and ((w >> 12) & 0xF) == 14
    if ((w >> 25) & 7) == 4:
        return ((w >> 20) & 1) == 1 and bool((w >> 14) & 1)
    return True


def is_computed_call(read_word, a: int, kind: str) -> bool:
    """True if the PC write at `a` is an indirect call: LR was set to a+4 earlier in the same
    basic block (add lr,pc,#imm or mov lr,pc) and nothing wrote LR in between."""
    if kind not in COMPUTED_CALL_KINDS:
        return False
    pc_cond = (read_word(a) >> 28) & 0xF
    for i in range(1, 17):
        s = a - 4 * i
        try:
            w = read_word(s)
        except ValueError:
            return False
        if classify(s, w).kind in BLOCK_END:
            return False
        # a setter under the same condition as the PC write is part of the same call
        if w >> 28 in (14, pc_cond) and is_lr_setter(s, (w & 0x0FFFFFFF) | 0xE0000000, a + 4):
            return True
        if may_write_lr(w):
            return False
    return False


def is_lr_pc_setter(w: int) -> bool:
    """True if w is a data-processing write to LR of a PC-relative value (add lr,pc,#imm / mov lr,pc),
    under any condition."""
    if ((w >> 26) & 3) != 0:
        return False
    if (w & 0x0E000090) == 0x00000090:
        return False
    op = (w >> 21) & 15
    s = (w >> 20) & 1
    if 8 <= op <= 11 and s == 0:
        return False
    if ((w >> 12) & 15) != 14 or not reads_pc(w):
        return False
    return True


def has_lr_local_call(insns: dict, read_word) -> bool:
    """True if some PC write that is not a computed call is preceded, in its basic block, by an LR
    setter: a local subroutine call (add lr,pc,#4 ; b sub) whose continuation is in this function."""
    for a in insns:
        kind = insns[a].kind
        if kind not in ("b", "ret", "bx", "dp_pc", "ldr_pc", "ldm_pc"):
            continue
        try:
            if is_computed_call(read_word, a, kind):
                continue
        except ValueError:
            continue
        for i in range(1, 17):
            s = a - 4 * i
            if s not in insns:          # stay inside this function's decoded instructions
                break
            try:
                w = read_word(s)
            except ValueError:
                break
            if classify(s, w).kind in BLOCK_END:
                break
            if is_lr_pc_setter(w):
                return True
            if may_write_lr(w):
                break
    return False
