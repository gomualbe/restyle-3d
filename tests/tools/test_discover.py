from pathlib import Path

import pytest

from fabstyle_tools.recomp.classify import classify
from fabstyle_tools.recomp.discover import discover
from fabstyle_tools.recomp.image import Image
from fabstyle_tools.variants import build_variant

BL_10 = 0xEB000002      # bl 0x100010 at 0x100000
BX_LR = 0xE12FFF1E
CMP_R0_2 = 0xE3500002   # cmp r0, #2
ADDLS_PC = 0x908FF100   # addls pc, pc, r0, lsl #2
OVERRIDES = {"extra_starts": [], "not_starts": []}


def b_word(addr, target, cond=0xE):
    return (cond << 28) | 0x0A000000 | ((((target - (addr + 8)) >> 2)) & 0xFFFFFF)


def make_image(words):
    code = bytearray(0x1BA000 + 0xEB04)
    for addr, w in words.items():
        off = addr - 0x100000
        code[off:off + 4] = w.to_bytes(4, "little")
    return Image(bytes(code))


def test_discovers_bl_target():
    img = make_image({0x100000: BL_10, 0x100004: BX_LR, 0x100010: BX_LR})
    funcs = discover(img, OVERRIDES)
    assert set(funcs) == {0x100000, 0x100010}


def test_jump_table_addls():
    img = make_image({
        0x100000: CMP_R0_2,
        0x100004: ADDLS_PC,
        0x100008: b_word(0x100008, 0x100030),  # default
        0x10000C: b_word(0x10000C, 0x100034),
        0x100010: b_word(0x100010, 0x100038),
        0x100014: b_word(0x100014, 0x10003C),
        0x100030: BX_LR,
        0x100034: BX_LR,
        0x100038: BX_LR,
        0x10003C: BX_LR,
    })
    funcs = discover(img, OVERRIDES)
    f = funcs[0x100000]
    assert len(f.jump_tables[0x100004]) == 3
    assert f.jump_tables[0x100004] == [0x100034, 0x100038, 0x10003C]


def test_tail_call_detected():
    img = make_image({
        0x100000: BL_10,
        0x100004: BX_LR,
        0x100010: b_word(0x100010, 0x100020),
        0x100020: BX_LR,
    })
    overrides = {"extra_starts": [0x100020], "not_starts": []}
    funcs = discover(img, overrides)
    assert 0x100010 in funcs[0x100010].tail_calls


@pytest.fixture(scope="module")
def jp_image_funcs(assets_path, mods_path):
    img = Image(build_variant("jp", assets_path, mods_path))
    return img, discover(img, OVERRIDES)


def test_jp_variant_function_count(jp_image_funcs):
    img, funcs = jp_image_funcs
    assert len(funcs) >= 4000
    assert 0x100000 in funcs
    assert all(img.in_text(s) for s in funcs)


def test_jp_prologues_are_function_starts(jp_image_funcs):
    img, funcs = jp_image_funcs
    pro = [a for a in range(0x100000, 0x2841FC, 4) if (img.word(a) & 0xFFFF4000) == 0xE92D4000]
    hit = sum(1 for a in pro if a in funcs)
    assert len(pro) == 4121
    assert hit >= 0.95 * len(pro)


MOV_R2_R0 = 0xE1A02000  # mov r2, r0
MOV_R1_R0 = 0xE1A01000  # mov r1, r0
PUSH_R4_LR = 0xE92D4010  # push {r4, lr}
MOV_R5_R5 = 0xE1A05005  # mov r5, r5
LDRCC_PC_R0 = 0x379FF100  # ldrcc pc, [pc, r0, lsl #2]
CMP_R0_3 = 0xE3500003   # cmp r0, #3


def test_fallthrough_into_next_start_is_recorded():
    img = make_image({
        0x100000: MOV_R1_R0,
        0x100004: MOV_R2_R0,
        0x100008: PUSH_R4_LR,
        0x10000C: BX_LR,
    })
    funcs = discover(img, OVERRIDES)
    assert funcs[0x100000].fallthrough == 0x100008
    assert funcs[0x100008].fallthrough is None
    assert funcs[0x100008].source == "prologue"


def test_ldrcc_dispatch_with_distant_cmp():
    table = [0x100030, 0x100034, 0x100038]
    words = {
        0x100000: CMP_R0_3,
        0x100004: MOV_R5_R5, 0x100008: MOV_R5_R5, 0x10000C: MOV_R5_R5, 0x100010: MOV_R5_R5,
        0x100014: LDRCC_PC_R0,
        0x100018: BX_LR,
        0x100030: BX_LR, 0x100034: BX_LR, 0x100038: BX_LR,
    }
    for i, t in enumerate(table):
        words[0x10001C + 4 * i] = t
    funcs = discover(make_image(words), OVERRIDES)
    assert funcs[0x100000].jump_tables[0x100014] == table


CAVE_EDGE_SRC, CAVE_EDGE_DST = 0x1E6178, 0x284F80


def test_en_variant_discovers_code_cave(assets_path, mods_path):
    img = Image(build_variant("en", assets_path, mods_path))
    funcs = discover(img, OVERRIDES)
    assert CAVE_EDGE_DST in funcs or any(
        CAVE_EDGE_DST in f.blocks for f in funcs.values())
    addrs = [b for f in funcs.values() for b in f.blocks]
    assert any(0x284200 <= a < 0x285000 for a in addrs)
    assert any(0x284200 <= a < 0x285000 for a in funcs)


def test_jp_has_no_code_in_cave(assets_path, mods_path):
    img = Image(build_variant("jp", assets_path, mods_path))
    funcs = discover(img, OVERRIDES)
    assert not any(0x284200 <= a < 0x285000 for a in funcs)
