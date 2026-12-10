"""Synthetic ARMv6K image with ~30 test functions for the recompiler differential test.

Words are produced by tiny encoders below (verified by capstone in tests/tools/test_emit.py).
Items per function: int (raw word), ("L", name) label marker, ("B", cond, name) branch,
("BL", cond, name) call, ("LIT", name) literal word holding a function address,
("TBL", [names]) address table, ("BTBL", [names]) table of B words.
"""
import struct
import sys
from pathlib import Path

BASE = 0x100000
TEXT_SIZE = 0x1000
AL = 14


def dp_imm(op, rd, rn, imm, s=0, cond=AL, rot=0):
    return (cond << 28) | 0x02000000 | (op << 21) | (s << 20) | (rn << 16) | (rd << 12) | (rot << 8) | imm


def dp_reg(op, rd, rn, rm, s=0, cond=AL, shtype=0, shamt=0):
    return (cond << 28) | (op << 21) | (s << 20) | (rn << 16) | (rd << 12) | (shamt << 7) | (shtype << 5) | rm


def ldst_imm(load, rd, rn, off, byte=False, cond=AL):
    return ((cond << 28) | 0x05000000 | (1 << 24) | (1 << 23) | (int(byte) << 22)
            | (load << 20) | (rn << 16) | (rd << 12) | off)


def strh_imm(load, rd, rn, off, cond=AL):
    return ((cond << 28) | (1 << 24) | (1 << 23) | (1 << 22) | (load << 20) | (rn << 16)
            | (rd << 12) | ((off >> 4) << 8) | 0xB0 | (off & 0xF))


def block(load, rn, reglist, p, u, w, cond=AL):
    return ((cond << 28) | 0x08000000 | (p << 24) | (u << 23) | (w << 21)
            | (load << 20) | (rn << 16) | reglist)


def mul(rd, rm, rs):
    return 0xE0000090 | (rd << 16) | (rs << 8) | rm


def vfp_s(base, sd, sn, sm):
    return (base | (((sd & 1)) << 22) | ((sn >> 1) << 16) | ((sd >> 1) << 12)
            | ((sn & 1) << 7) | ((sm & 1) << 5) | (sm >> 1))


def vmov_sr(sn, rt, to_core=False):
    return 0xEE000A10 | (int(to_core) << 20) | ((sn >> 1) << 16) | (rt << 12) | ((sn & 1) << 7)


MOV = lambda rd, imm, rot=0: dp_imm(13, rd, 0, imm, rot=rot)
ADD = lambda rd, rn, rm: dp_reg(4, rd, rn, rm)
ADDI = lambda rd, rn, imm: dp_imm(4, rd, rn, imm)
SUBSI = lambda rd, rn, imm: dp_imm(2, rd, rn, imm, s=1)
CMPI = lambda rn, imm: dp_imm(10, 0, rn, imm, s=1)
CMP = lambda rn, rm: dp_reg(10, 0, rn, rm, s=1)
PUSH = lambda lst: block(0, 13, lst, 1, 0, 1)
POP = lambda lst: block(1, 13, lst, 0, 1, 1)
BX = lambda rm: 0xE12FFF10 | rm
BLX = lambda rm: 0xE12FFF30 | rm
R4_SCRATCH = dp_imm(13, 4, 0, 0x08, rot=4)     # mov r4, #0x08000000


def _branch(base_op, cond, addr, target):
    off = ((target - (addr + 8)) >> 2) & 0xFFFFFF
    return (cond << 28) | base_op | off


# name -> items. Labels are global names; function names are labels at function start.
FUNCTIONS = [
    ("f_ret", [MOV(0, 7), BX(14)]),
    ("f_add3", [ADD(0, 0, 1), ADD(0, 0, 2), BX(14)]),
    ("f_cond_mov", [CMP(0, 1), dp_imm(13, 2, 0, 1, cond=11), dp_imm(13, 2, 0, 2, cond=10),
                    dp_reg(13, 0, 0, 2), BX(14)]),
    ("f_loop_sum", [MOV(0, 0), MOV(1, 10), ("L", "ls.loop"), ADD(0, 0, 1), SUBSI(1, 1, 1),
                    ("B", 1, "ls.loop"), BX(14)]),
    ("f_call_leaf", [PUSH(0x4010), ("BL", AL, "f_add3"), POP(0x8010)]),
    ("f_tail", [("B", AL, "f_ret")]),
    ("f_branch_int", [CMPI(0, 5), ("B", 0, "bi.eq"), ADDI(0, 0, 1), ("B", AL, "bi.end"),
                      ("L", "bi.eq"), dp_imm(2, 0, 0, 1), ("L", "bi.end"), BX(14)]),
    ("f_mul", [mul(0, 1, 2), BX(14)]),
    ("f_shift", [dp_reg(13, 0, 0, 1, shamt=3), dp_reg(12, 0, 0, 2, shtype=1, shamt=1), BX(14)]),
    ("f_mem", [PUSH(0x4010), R4_SCRATCH, ldst_imm(0, 0, 4, 0), ldst_imm(1, 1, 4, 4),
               ADD(0, 0, 1), ldst_imm(0, 0, 4, 8), POP(0x8010)]),
    ("f_ldm_stm", [PUSH(0x4070), R4_SCRATCH, block(0, 4, 0x000F, 0, 1, 0),
                   block(1, 4, 0x01E0, 0, 1, 0), ADD(0, 5, 8), POP(0x8070)]),
    ("f_byte_half", [PUSH(0x4010), R4_SCRATCH, ldst_imm(1, 1, 4, 1, byte=True),
                     strh_imm(0, 1, 4, 2), ADD(0, 0, 1), POP(0x8010)]),
    ("f_mla", [0xE0203291, BX(14)]),
    ("f_umull", [0xE0810392, BX(14)]),
    ("f_clz_rev", [0xE16F0F11, 0xE6BF0F31, 0xE6AF0071, BX(14)]),
    ("f_jt", [dp_imm(0, 0, 0, 3), CMPI(0, 4), 0x379FF100 | 0, ("L", "jt.def"), BX(14),
              ("TBL", ["jt.c0", "jt.c1", "jt.c2", "jt.c3"]),
              ("L", "jt.c0"), MOV(1, 10), BX(14),
              ("L", "jt.c1"), MOV(1, 11), BX(14),
              ("L", "jt.c2"), MOV(1, 12), BX(14),
              ("L", "jt.c3"), MOV(1, 13), BX(14)]),
    ("f_jt_add", [dp_imm(0, 0, 0, 3), CMPI(0, 3), 0x908FF100 | 0, BX(14),
                  ("BTBL", ["ja.c0", "ja.c1", "ja.c2", "ja.c3"]),
                  ("L", "ja.c0"), MOV(1, 20), BX(14),
                  ("L", "ja.c1"), MOV(1, 21), BX(14),
                  ("L", "ja.c2"), MOV(1, 22), BX(14),
                  ("L", "ja.c3"), MOV(1, 23), BX(14)]),
    ("f_blx_reg", [PUSH(0x4010), ("LDRPC1", 4), BLX(1), POP(0x8010), ("LIT", "f_ret")]),
    ("f_svc", [MOV(0, 3), 0xEF000012, BX(14)]),
    ("f_vfp_add", [vmov_sr(1, 0), vmov_sr(2, 1), vfp_s(0xEE300A00, 0, 1, 2),
                   vmov_sr(0, 0, to_core=True), BX(14)]),
    ("f_vfp_denorm", [MOV(0, 0x80, rot=8), MOV(1, 0x3F, rot=4), vmov_sr(1, 0), vmov_sr(2, 1),
                      vfp_s(0xEE200A00, 0, 1, 2), vmov_sr(0, 0, to_core=True), BX(14)]),
    ("f_tls", [0xEE1D0F70, BX(14)]),
    ("f_excl", [PUSH(0x4010), R4_SCRATCH, 0xE1940F9F, 0xE1841F92, POP(0x8010)]),
    ("f_nested", [PUSH(0x4010), ("BL", AL, "f_add3"), ("BL", 0, "f_cond_mov"), POP(0x8010)]),
    ("f_bx_nonlr", [dp_reg(13, 3, 0, 14), BX(3)]),
    ("f_dp_pc", [dp_reg(13, 3, 0, 14), dp_reg(13, 15, 0, 3)]),
    ("f_ldr_pc", [0xE59FF000, MOV(0, 0), ("LIT", "f_ret")]),
    ("f_cond_tail", [CMPI(0, 0), ("B", 1, "f_ret"), BX(14)]),
    ("f_fall", [MOV(0, 2)]),
    ("f_push_ret", [PUSH(0x4010), MOV(0, 9), POP(0x8010)]),
    # bl, then frame pop with a post-indexed ldr pc (return; SP restored to entry)
    ("f_ldrsp_ret", [dp_imm(2, 13, 13, 0x18), ldst_imm(0, 14, 13, 4), ("BL", AL, "f_add3"),
                     dp_imm(4, 13, 13, 4), 0xE49DF014]),
    # computed call: add lr,pc,#4 ; ldr r3,[table] ; add pc,r3,r5 ; return point; pop
    ("f_compcall", [PUSH(0x4010), R4_SCRATCH, ("LDRLIT", 5, "lit.compcall"),
                    ldst_imm(0, 5, 4, 16), MOV(5, 0), dp_imm(4, 14, 15, 4),
                    ldst_imm(1, 3, 4, 16), dp_reg(4, 15, 3, 5), MOV(0, 0x55), POP(0x8010),
                    ("L", "lit.compcall"), ("LIT", "f_ret")]),
    # computed jump (not a call) to a label inside the function; dispatch_jump interprets to return
    ("f_midjump", [PUSH(0x4010), dp_imm(2, 13, 13, 8), ("LDRLIT", 3, "lit.mj"),
                   dp_reg(13, 15, 0, 3), ("L", "mj.target"), dp_imm(4, 13, 13, 8), POP(0x8010),
                   ("L", "lit.mj"), ("LIT", "mj.target")]),
    # local subroutine call: add lr,pc,#4 ; b sub ; dead word ; continuation (lr = pc+12)
    ("f_localcall", [PUSH(0x4010), dp_imm(4, 14, 15, 4), ("B", AL, "lc.sub"), MOV(0, 0x77),
                     ("L", "lc.cont"), ADDI(0, 0, 1), POP(0x8010),
                     ("L", "lc.sub"), MOV(1, 3), BX(14)]),
    # computed jump to a real start (f_add3) while r14 is an in-function continuation (not lr0)
    ("f_jr_known", [PUSH(0x4010), ("LDRLIT", 3, "lit.jk"), ("LDRLIT", 14, "lit.cont"),
                    dp_reg(13, 15, 0, 3), ("L", "jk.cont"), MOV(0, 0x33), POP(0x8010),
                    ("L", "lit.jk"), ("LIT", "f_add3"),
                    ("L", "lit.cont"), ("LIT", "jk.cont")]),
    # computed call: mov lr,pc ; mov pc,r3 (r3 = f_add3) ; continuation returns to mov+8
    ("f_movcall", [PUSH(0x4010), ("LDRLIT", 3, "lit.mc"), 0xE1A0E00F,
                   dp_reg(13, 15, 0, 3), MOV(0, 0x44), POP(0x8010),
                   ("L", "lit.mc"), ("LIT", "f_add3")]),
    # overwrites lr, then bx lr to an in-function continuation (not lr0): the continuation pops pc
    ("f_lr_overwrite", [PUSH(0x4010), ("LDRLIT", 14, "lit.lro"), BX(14), ("L", "lro.cont"),
                        MOV(0, 0x66), POP(0x8010), ("L", "lit.lro"), ("LIT", "lro.cont")]),
    # conditional pop: popne {r4,pc} returns; otherwise fall through to the unconditional pop
    ("f_cond_popne", [PUSH(0x4010), CMPI(0, 0), block(1, 13, 0x8010, 0, 1, 1, cond=1),
                      MOV(0, 9), POP(0x8010)]),
    # conditional bx: bxeq lr (cond EQ) returns when r0 == 0, else the mov and bx lr
    ("f_cond_bxeq", [CMPI(0, 0), 0x012FFF1E, MOV(0, 9), BX(14)]),
]


def assemble():
    """Two-pass encoding. Returns (text bytes, {name: addr})."""
    addr_of, pos = {}, BASE
    for name, items in FUNCTIONS:
        addr_of[name] = pos
        for it in items:
            if isinstance(it, int):
                pos += 4
            elif it[0] == "L":
                addr_of[it[1]] = pos
            elif it[0] in ("B", "BL", "LIT", "LDRPC1", "LDRLIT"):
                pos += 4
            else:
                pos += 4 * len(it[1])
    words = []
    pos = BASE
    for name, items in FUNCTIONS:
        for it in items:
            if isinstance(it, int):
                words.append(it)
                pos += 4
            elif it[0] == "L":
                continue
            elif it[0] == "B":
                words.append(_branch(0x0A000000, it[1], pos, addr_of[it[2]]))
                pos += 4
            elif it[0] == "BL":
                words.append(_branch(0x0B000000, it[1], pos, addr_of[it[2]]))
                pos += 4
            elif it[0] == "LIT":
                words.append(addr_of[it[1]])
                pos += 4
            elif it[0] == "LDRLIT":  # ldr rd, [pc, #off] to a label placed later in the image
                off = addr_of[it[2]] - (pos + 8)
                assert 0 <= off < 4096, it
                words.append(0xE59F0000 | (it[1] << 12) | off)
                pos += 4
            elif it[0] == "LDRPC1":
                words.append(0xE59F1004)  # ldr r1, [pc, #4] -> the LIT two words later
                pos += 4
            elif it[0] == "TBL":
                for lab in it[1]:
                    words.append(addr_of[lab])
                    pos += 4
            elif it[0] == "BTBL":
                for lab in it[1]:
                    words.append(_branch(0x0A000000, AL, pos, addr_of[lab]))
                    pos += 4
    return b"".join(struct.pack("<I", w) for w in words), addr_of


def build():
    """Full-size code image (VA-indexed from 0x100000) plus fixture starts by name."""
    from fabstyle_tools.recomp.image import TEXT_BASE  # noqa: F401  (layout check)
    text, addr_of = assemble()
    code = bytearray(0x1BA000 + 0xEB04)
    code[:len(text)] = text
    return bytes(code), text, addr_of


def write_fixture_c(path, text, starts, fz_denorm):
    """C file the differential test links: image bytes and the fixture start addresses."""
    body = ",".join(str(b) for b in text)
    starts_c = ",".join(f"0x{s:08X}u" for s in starts)
    src = ('#include <stddef.h>\n#include <stdint.h>\n'
           f"const uint32_t g_fixture_base = 0x{BASE:08X}u;\n"
           f"const uint8_t g_fixture_text[{len(text)}] = {{{body}}};\n"
           f"const size_t g_fixture_text_size = {len(text)};\n"
           f"const uint32_t g_fixture_starts[] = {{{starts_c}}};\n"
           f"const size_t g_fixture_count = {len(starts)};\n"
           f"const uint32_t g_fixture_fz_denorm = 0x{fz_denorm:08X}u;\n")
    Path(path).write_text(src, encoding="utf-8")


def main(argv=None):
    from fabstyle_tools.recomp.discover import discover
    from fabstyle_tools.recomp.emit import emit_all
    from fabstyle_tools.recomp.image import Image
    argv = sys.argv[1:] if argv is None else argv
    out = Path(argv[0])
    code, text, addr_of = build()
    starts = sorted(addr_of[name] for name, _ in FUNCTIONS)
    funcs = discover(Image(code), {"extra_starts": starts, "not_starts": []})
    emit_all(code, funcs, out)
    write_fixture_c(out / "fixture_image.c", text, starts, addr_of["f_vfp_denorm"])
    print(f"{len(funcs)} functions discovered, {len(starts)} fixtures -> {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
