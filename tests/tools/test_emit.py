import struct
import sys
from pathlib import Path

from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM

from fabstyle_tools.recomp.classify import classify
from fabstyle_tools.recomp.discover import Function
from fabstyle_tools.recomp.emit import body_lines, emit_all, helper_for, split_chunks

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tests" / "recomp_fixtures"))
import fixtures  # noqa: E402

BX_LR = 0xE12FFF1E


def fake_function(start: int) -> Function:
    f = Function(start=start)
    f.insns[start] = classify(start, BX_LR)
    return f


def test_splits_500_per_file(tmp_path):
    funcs = {0x100000 + 8 * i: fake_function(0x100000 + 8 * i) for i in range(1201)}
    emit_all(b"\0" * 16, funcs, tmp_path)
    files = sorted(tmp_path.glob("funcs_*.c"))
    assert len(files) == 3
    assert [len(split_chunks(sorted(funcs))[i]) for i in range(3)] == [500, 500, 201]


def test_name_format(tmp_path):
    funcs = {0x100000: fake_function(0x100000)}
    emit_all(b"\0" * 16, funcs, tmp_path)
    text = (tmp_path / "funcs_000.c").read_text(encoding="utf-8")
    assert "void func_00100000(CPUContext* ctx)" in text
    assert "func_00100000" in (tmp_path / "funcs.h").read_text(encoding="utf-8")
    assert "{0x00100000u, func_00100000}" in (tmp_path / "func_table.c").read_text(encoding="utf-8")


def test_helper_for_matches_arm_exec_normal_classes():
    assert helper_for(0xE0800001) == "dataproc"    # ADD
    assert helper_for(0xE0000291) == "multiply"    # MUL
    assert helper_for(0xE16F0F11) == "misc"        # CLZ
    assert helper_for(0xE6BF0F31) == "media"       # REV
    assert helper_for(0xE92D4010) == "ldstm"       # PUSH
    assert helper_for(0xEE300A81) == "vfp"         # VADD.F32
    assert helper_for(0xEE1D0F70) == "cp15"        # MRC p15
    assert helper_for(0xF57FF01F) == "excl"       # CLREX
    assert helper_for(0xF5D1F000) is None          # PLD hint
    assert helper_for(0xF7000010) == "UNIMPL"      # SVC space with bit 24 set


def test_fixture_words_disassemble_as_intended():
    cs = Cs(CS_ARCH_ARM, CS_MODE_ARM)
    text, addr_of = fixtures.assemble()
    first = next(cs.disasm(struct.pack("<I", struct.unpack_from("<I", text, 0)[0]), 0x100000))
    assert (first.mnemonic, first.op_str) == ("mov", "r0, #7")
    assert addr_of["f_ret"] == 0x100000
    # 39 fixture functions
    assert len(fixtures.FUNCTIONS) == 39


def test_post_indexed_ldr_pc_is_return():
    # ldr pc, [sp], #0x14 (frame pop) and #4 are both returns
    assert classify(0x100000, 0xE49DF014).kind == "ret"
    assert classify(0x100000, 0xE49DF004).kind == "ret"


def test_computed_call_detected_only_with_lr_setter():
    from fabstyle_tools.recomp.classify import is_computed_call
    base = fixtures.assemble()[1]["f_compcall"]
    text, _ = fixtures.assemble()
    code = bytearray(0x1BA000 + 0xEB04)
    code[:len(text)] = text
    read = lambda a: struct.unpack_from("<I", code, a - 0x100000)[0]
    call_site = base + 28                          # add pc, r3, r5
    assert read(call_site) == 0xE083F005
    assert is_computed_call(read, call_site, "dp_pc")
    assert not is_computed_call(read, call_site, "bl")   # kind check
    # the jump in f_midjump has no LR setter before it
    mj = fixtures.assemble()[1]["f_midjump"] + 12       # mov pc, r3
    assert read(mj) == 0xE1A0F003
    assert not is_computed_call(read, mj, "dp_pc")


def _emit_fixtures(tmp_path):
    from fabstyle_tools.recomp.discover import discover
    from fabstyle_tools.recomp.image import Image
    code, _text, addr_of = fixtures.build()
    starts = sorted(addr_of[name] for name, _ in fixtures.FUNCTIONS)
    funcs = discover(Image(code), {"extra_starts": starts, "not_starts": []})
    emit_all(code, funcs, tmp_path)
    return (tmp_path / "funcs_000.c").read_text(encoding="utf-8"), addr_of, funcs


def test_local_subroutine_call_becomes_interp_thunk(tmp_path):
    src, addr_of, _ = _emit_fixtures(tmp_path)
    a = addr_of["f_localcall"]
    assert (f"void func_{a:08X}(CPUContext* ctx)\n{{\n"
            f"    interp_run_c(ctx, 0x{a:08X}u, ctx->r[14]);\n}}") in src


def test_known_start_jump_is_not_thunk_and_uses_dispatch_jump(tmp_path):
    src, addr_of, _ = _emit_fixtures(tmp_path)
    a = addr_of["f_jr_known"]
    body = src.split(f"void func_{a:08X}(CPUContext* ctx)", 1)[1].split("\n}\n", 1)[0]
    assert "dispatch_jump(" in body
    assert "interp_run_c" not in body


def test_lr_setter_detection():
    from fabstyle_tools.recomp.classify import is_lr_pc_setter
    assert is_lr_pc_setter(0xE28FE004)      # add lr, pc, #4
    assert is_lr_pc_setter(0xE1A0E00F)      # mov lr, pc
    assert not is_lr_pc_setter(0xE1A0E001)  # mov lr, r1
    assert not is_lr_pc_setter(0xE59FE000)  # ldr lr, [pc]


def test_branch_out_of_function_is_tail_jump():
    from fabstyle_tools.recomp.emit import body_lines
    start = 0x100000
    b_word = 0xEA000000 | (((0x100200 - (start + 8)) >> 2) & 0xFFFFFF)  # b 0x100200 (outside)
    f = Function(start=start)
    f.insns[start] = classify(start, b_word)
    text = "\n".join(body_lines(f, {start}, lambda a, k: False))
    assert "goto" not in text
    assert "dispatch_indirect(ctx, 0x00100200u);\nreturn;" in text


def test_mov_lr_pc_setter_is_recognised():
    from fabstyle_tools.recomp.classify import is_lr_setter
    assert is_lr_setter(0x100000, 0xE1A0E00F, 0x100008)      # mov lr, pc
    assert not is_lr_setter(0x100000, 0xE1A0E00F, 0x10000C)
    assert is_lr_setter(0x100000, 0xE28FE004, 0x10000C)      # add lr, pc, #4 (pc+8+4)


def test_lr_pc_setter_rejects_misc_and_multiply_space():
    from fabstyle_tools.recomp.classify import is_lr_pc_setter
    assert not is_lr_pc_setter(0xE10FE00F)     # mrs lr, cpsr (misc space, S=0)
    assert not is_lr_pc_setter(0xE02EE391)     # multiply space: bits 7:4 = 1001
    assert is_lr_pc_setter(0x128FE004)         # add lr, pc, #4 under cond NE (any condition)


def test_mov_lr_pc_computed_call_is_not_a_thunk(tmp_path):
    src, addr_of, _ = _emit_fixtures(tmp_path)
    a = addr_of["f_movcall"]
    body = src.split(f"void func_{a:08X}(CPUContext* ctx)", 1)[1].split("\n}\n", 1)[0]
    assert "interp_run_c" not in body
    assert "dispatch_indirect(" in body


def test_branch_out_of_image_is_fault_stub():
    from fabstyle_tools.recomp.emit import body_lines
    start = 0x100000
    b_word = 0xEA000000 | (((0x300000 - (start + 8)) >> 2) & 0xFFFFFF)  # b 0x300000 (outside text)
    f = Function(start=start)
    f.insns[start] = classify(start, b_word)
    text = "\n".join(body_lines(f, {start}, lambda a, k: False))
    assert f"fab_unimplemented(0x{b_word:08X}u);" in text
    assert "dispatch_indirect" not in text
    assert "goto" not in text


def test_jp_thunk_count_is_18(assets_path, tmp_path):
    from fabstyle_tools.recomp.discover import discover, load_overrides
    from fabstyle_tools.recomp.image import Image
    code = (assets_path / "exefs" / "code.bin").read_bytes()
    funcs = discover(Image(code), load_overrides())
    emit_all(code, funcs, tmp_path)
    import json
    manifest = json.loads((tmp_path / "manifest.json").read_text(encoding="utf-8"))
    assert len(manifest["thunks"]) == 18


def test_entry_not_lowest_address_jumps_to_entry(tmp_path):
    f = Function(start=0x200000)
    f.insns[0x200000] = classify(0x200000, BX_LR)
    f.insns[0x100000] = classify(0x100000, 0xEF000022)

    lines = body_lines(f, {0x200000}, lambda a, kind: False)
    assert lines[0] == "goto L_00200000;"
    assert any("L_00200000: ;" in line for line in lines)

    g = fake_function(0x100000)
    other_lines = body_lines(g, {0x100000}, lambda a, kind: False)
    assert not other_lines[0].startswith("goto")


def test_func_table_carries_the_code_sha256(tmp_path):
    import hashlib

    code = bytes(range(16)) * 4
    funcs = {0x100000: fake_function(0x100000)}

    emit_all(code, funcs, tmp_path)

    text = (tmp_path / "func_table.c").read_text(encoding="utf-8")
    expected_line = 'const char g_code_sha256[] = "%s";' % hashlib.sha256(code).hexdigest()

    lines = text.splitlines()
    assert lines.count(expected_line) == 1, (
        "expected exactly one line %r in func_table.c, got:\n%s" % (expected_line, text)
    )
