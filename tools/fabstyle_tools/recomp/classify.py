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
        if P == 0 and U == 1 and I == 0 and Rn == 13 and (insn & 0xFFF) == 4:
            return "ret"  # ldr pc, [sp], #4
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
