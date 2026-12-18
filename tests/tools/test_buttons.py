"""Tests for the English button pictures: synthetic textures, and the real dump when present."""
import json
import struct
from pathlib import Path

import pytest

from fabstyle_tools import buttons, cityhash, english, fontpack, pica

REPO = Path(__file__).resolve().parents[2]
FACE = (240, 220, 210, 255)
INK = (90, 60, 50, 255)


def rgba8_g1t(rows: list[list[tuple]]) -> bytes:
    """A one-texture G1T file (RGBA8) holding rows in memory order."""
    h, w = len(rows), len(rows[0])
    data = bytearray(w * h * 4)
    for ty in range(0, h, 8):
        for tx in range(0, w, 8):
            tile = (ty // 8 * (w // 8) + tx // 8) * 64
            for m in range(64):
                p = pica._MORTON[m]
                r, g, b, a = rows[ty + p // 8][tx + p % 8]
                data[(tile + m) * 4:(tile + m) * 4 + 4] = bytes((a, b, g, r))
    dims = (h.bit_length() - 1) << 4 | (w.bit_length() - 1)
    entry = bytes((0x10, 0x09, dims, 0, 0, 0, 0, 0)) + bytes(data)
    table = 0x20
    header = b"GT1G0600" + struct.pack("<III", table + 4 + len(entry), table, 1)
    return header.ljust(table, b"\0") + struct.pack("<I", 4) + entry


def button_rows() -> list[list[tuple]]:
    """64x64: three 20-row buttons stacked (rows 2..61, upright), each with a dark label."""
    up = [[(0, 0, 0, 0)] * 64 for _ in range(64)]
    for band in range(3):
        top = 2 + band * 20
        for y in range(top, top + 20):
            for x in range(4, 60):
                up[y][x] = INK if top + 7 <= y <= top + 12 and 16 <= x <= 40 else FACE
    return up[::-1]  # memory order: row 0 at the bottom


@pytest.fixture
def texture():
    return pica.g1t_textures(rgba8_g1t(button_rows()))[0]


def test_decode_reads_back_synthetic_texture(texture):
    assert texture.pica_format == 0 and (texture.width, texture.height) == (64, 64)
    assert [tuple(r[i:i + 4]) for r in pica.decode(texture) for i in range(0, 256, 4)] == \
        [px for row in button_rows() for px in row]


def test_cityhash_of_nothing():
    assert cityhash.cityhash64(b"") == 0x9AE16A3B2F90404F


def test_draw_button_replaces_label(texture):
    w, h, rows = buttons.draw_button(texture, "I", buttons.load_font())
    assert (w, h) == (64 * buttons.SCALE, 64 * buttons.SCALE) and len(rows) == h
    up = rows[::-1]
    S = buttons.SCALE
    for band in range(3):
        mid = (2 + band * 20 + 10) * S
        # the old label's left end is face colour again
        px = up[mid][18 * S * 4:18 * S * 4 + 4]
        assert all(abs(px[k] - FACE[k]) < 12 for k in range(3))
        # the new label is drawn dark at the centre of the button
        dark = [x for x in range(28 * S, 36 * S) if sum(up[mid][x * 4:x * 4 + 3]) < sum(INK[:3]) + 120]
        assert dark, f"no label in button {band}"


def test_write_pack_names_and_checks_source(texture, tmp_path):
    g1t = rgba8_g1t(button_rows())
    label = {"file": "/UI/x.g1t", "index": 0, "src": texture.bytes_hash(), "en": "OK"}
    out = buttons.write_pack({"/UI/x.g1t": g1t}, [label], tmp_path)
    assert [p.name for p in out] == [texture.pack_name()]
    assert out[0].read_bytes()[:8] == b"\x89PNG\r\n\x1a\n"
    with pytest.raises(buttons.ButtonError, match="not the one"):
        buttons.write_pack({"/UI/x.g1t": g1t}, [dict(label, src="0" * 16)], tmp_path)
    with pytest.raises(buttons.ButtonError, match="not in the dump"):
        buttons.write_pack({}, [label], tmp_path)


def test_label_font_has_every_character_of_the_labels():
    font = buttons.load_font()
    for lb in buttons.load_labels(english.default_translations() / "ui" / "buttons.json"):
        assert lb["en"].isascii() and all(c in font["glyphs"] for c in lb["en"]), lb
        assert len(lb["src"]) == 16


def test_real_dump_names_match_zakuro():
    """The font atlas's pack names, computed here, are the ones Zakuro gave its dump."""
    raw = REPO / "original_assets" / "romfs" / "UI" / "font.g1t"
    if not raw.exists():
        pytest.skip("real dump not available")
    names = [t.pack_name() for t in pica.g1t_textures(raw.read_bytes())]
    assert names == list(fontpack.PACK_NAMES)
