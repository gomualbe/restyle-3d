"""Tests for the month names: synthetic G1T files and program, and the real dump when present."""
import struct
from pathlib import Path

import pytest

from fabstyle_tools import buttons, codetext, months, pica

REPO = Path(__file__).resolve().parents[2]
NAMES = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"]


def _g1t(textures: list[tuple[int, int, int]]) -> bytes:
    """A G1T file of (format byte, width, height) textures, each filled with its own byte."""
    count = len(textures)
    entries = []
    for n, (fmt, w, h) in enumerate(textures):
        head = bytes([0x10, fmt, (w.bit_length() - 1) | (h.bit_length() - 1) << 4, 0, 0, 0x10, 0x21, 0])
        entries.append(head + bytes([n + 1]) * (w * h * pica.G1T_FORMATS[fmt][1] // 8))
    head = bytearray(b"GT1G0500" + bytes(0x14)) + bytes(4 * count)
    table = len(head)
    offs, pos = [], 4 * count
    for e in entries:
        offs.append(pos)
        pos += len(e)
    out = head + b"".join(struct.pack("<I", o) for o in offs) + b"".join(entries)
    struct.pack_into("<IIII", out, 0x08, len(out), table, count, 5)
    return bytes(out)


def _date_window() -> bytes:
    return _g1t([(0x3D, 128, 64), (0x3D, 128, 64), (0x3C, 128, 16), (0x3C, 128, 8)])


def _start_month() -> bytes:
    return _g1t([(0x09, 512, 128)] + [(0x09, 64, 64)] * 14)


def test_date_window_strip_grows_and_keeps_the_rest():
    raw = _date_window()
    out, strip, big = months.date_window(raw, buttons.load_font(), NAMES)
    old, new = pica.g1t_textures(raw), pica.g1t_textures(out)
    assert [(t.width, t.height) for t in new] == [(128, 64), (128, 64), (512, 16), (128, 8)]
    assert [t.data for i, t in enumerate(new) if i != 2] == [t.data for i, t in enumerate(old) if i != 2]
    assert (strip.width, strip.height) == (512, 16)
    assert len(big) == 16 * buttons.SCALE and len(big[0]) == 512 * buttons.SCALE * 4
    rows = pica.decode(new[2])[::-1]
    assert rows == [r[:128 * 4] + rows[y][128 * 4:] for y, r in enumerate(pica.decode(old[2])[::-1])]
    april = [rows[y][x * 4] for y in range(16) for x in range(months.CELL0 + 3 * months.CELL,
                                                              months.CELL0 + 4 * months.CELL)]
    assert min(april) < 160  # ink in April's cell


def test_start_month_gets_twelve_pictures():
    raw = _start_month()
    out, named = months.start_month(raw, buttons.load_font(), NAMES)
    new = pica.g1t_textures(out)
    assert len(new) == 27
    assert [t.data for t in new[:15]] == [t.data for t in pica.g1t_textures(raw)]
    assert all((t.width, t.height, t.g1t_format) == (128, 64, 0x09) for t in new[15:])
    assert [t.index for t, _ in named] == list(range(15, 27))
    assert len({t.data for t in new[15:]}) == 12


def test_other_files_refused():
    with pytest.raises(months.MonthError):
        months.date_window(_start_month(), buttons.load_font(), NAMES)
    with pytest.raises(months.MonthError):
        months.start_month(_date_window(), buttons.load_font(), NAMES)


def test_code_changes_check_the_program():
    code = bytearray(0x110000)
    for off, old, _ in months.CODE:
        struct.pack_into("<I", code, off, old)
    changes = months.code_changes(bytes(code))
    assert [(off, struct.unpack("<I", b)[0]) for off, b in changes] == [(o, n) for o, _, n in months.CODE]
    code[months.CODE[0][0]] ^= 1
    with pytest.raises(months.MonthError):
        months.code_changes(bytes(code))


def test_code_changes_go_into_the_ips():
    code = bytes(0x200000)
    ips = codetext.pack(code, [], extra=[(0x0B2798, b"\x01\x3c\x84\xe2")])
    assert ips == b"PATCH" + bytes([0x0B, 0x27, 0x98, 0, 4]) + b"\x01\x3c\x84\xe2" + b"EOF"


def test_names_file(tmp_path):
    p = tmp_path / "months.json"
    p.write_text('{"names": ["a", "b"]}', encoding="utf-8")
    with pytest.raises(months.MonthError):
        months.load(p)


def test_code_words_are_the_instructions_meant():
    capstone = pytest.importorskip("capstone")
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    asm = [next(md.disasm(struct.pack("<I", new), off + codetext.BASE)) for off, _, new in months.CODE]
    text = [f"{i.mnemonic} {i.op_str}".strip() for i in asm]
    assert text[:4] == ["add r3, r4, #0x100", "lsl r1, r0, #5", "add r1, r1, #0x80", "strh r1, [r3, #0x1c]"]
    assert text[12] == "pop {r4, pc}"
    assert text[14] == "add r0, r6, #0xf" and text[-1] == "mov r1, #0xb5"


def test_real_program_and_files():
    code_path = REPO / "original_assets" / "exefs" / "code.bin"
    if not code_path.exists():
        pytest.skip("real dump not available")
    assert len(months.code_changes(code_path.read_bytes())) == len(months.CODE)
    romfs = REPO / "original_assets" / "romfs"
    font = buttons.load_font()
    months.date_window((romfs / "UI" / "DateWindow.g1t").read_bytes(), font, NAMES)
    months.start_month((romfs / "MyRoom" / "StartMonth.g1t").read_bytes(), font, NAMES)
