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


def test_en_variant_discovers_code_cave(assets_path, mods_path):
    img = Image(build_variant("en", assets_path, mods_path))
    funcs = discover(img, OVERRIDES)
    addrs = [b for f in funcs.values() for b in f.blocks]
    assert any(0x184200 <= a < 0x185000 for a in addrs)
