"""Tests for the font texture pack."""
import hashlib
import struct
import zlib

import pytest

from fabstyle_tools import fontpack


def g1t(textures):
    """A G1T file holding (fmt, log2 w, log2 h, data) textures."""
    table = 0x24
    entries, offs, pos = [], [], 4 * len(textures)
    for fmt, lw, lh, data in textures:
        offs.append(pos)
        e = bytes((0x10, fmt, (lw << 4) | lh, 0, 0, 0x10, 0x21, 0)) + data
        entries.append(e)
        pos += len(e)
    body = b"".join(struct.pack("<I", o) for o in offs) + b"".join(entries)
    head = b"GT1G0500" + struct.pack("<III", table + len(body), table, len(textures))
    return head.ljust(table, b"\0") + body


def png_pixels(png):
    """(width, height, RGBA rows) of a PNG written by png_alpha."""
    w, h = struct.unpack(">II", png[16:24])
    idat = png[png.index(b"IDAT") + 4:png.index(b"IEND") - 8]
    raw = zlib.decompress(idat)
    rows = [raw[y * (w * 4 + 1):(y + 1) * (w * 4 + 1)] for y in range(h)]
    assert all(r[0] == 0 for r in rows)
    return w, h, [r[1:] for r in rows]


def test_g1t_textures_reads_size_format_and_data():
    data = bytes(range(32))
    [(w, h, fmt, got)] = fontpack.g1t_textures(g1t([(0x44, 3, 3, data)]))
    assert (w, h, fmt, got) == (8, 8, 0x44, data)


def test_g1t_rejects_other_files():
    with pytest.raises(ValueError):
        fontpack.g1t_textures(b"PNG0" + bytes(64))


def test_decode_a4_morton_order_and_nibbles():
    data = bytearray(32)
    data[0] = 0x2F   # tile pos 0 -> (0,0) low nibble 15, pos 1 -> (1,0) high nibble 2
    data[1] = 0x10   # pos 3 -> (1,1) high nibble 1
    px = fontpack.decode_a4(bytes(data), 8, 8)
    assert px[0] == 255 and px[1] == 34 and px[8 + 1] == 17 and px[8] == 0


def test_decode_a4_second_tile_is_to_the_right():
    data = bytearray(64)
    data[32] = 0x0F
    px = fontpack.decode_a4(bytes(data), 16, 8)
    assert px[8] == 255 and px[0] == 0


def test_png_alpha_scales_each_pixel():
    w, h, rows = png_pixels(fontpack.png_alpha(bytes((0, 255)), 2, 1, 4))
    assert (w, h) == (8, 4)
    assert all(r == bytes((0, 0, 0, 0)) * 4 + bytes((0, 0, 0, 255)) * 4 for r in rows)


def test_write_pack_skips_a_modified_font(tmp_path):
    assert fontpack.write_pack(g1t([(0x44, 3, 3, bytes(32))]), tmp_path / "t") == []
    assert not (tmp_path / "t").exists()


def test_write_pack_names_match_the_dump(tmp_path, monkeypatch):
    raw = g1t([(0x44, 3, 3, bytes(32)), (0x44, 3, 3, bytes(32))])
    monkeypatch.setattr(fontpack, "FONT_SHA256", hashlib.sha256(raw).hexdigest())
    written = fontpack.write_pack(raw, tmp_path / "t")
    assert [p.name for p in written] == list(fontpack.PACK_NAMES)
    assert png_pixels(written[0].read_bytes())[:2] == (8 * fontpack.SCALE, 8 * fontpack.SCALE)


def test_install_from_real_rom(tmp_path):
    """The local dump gives the two enlarged atlas pictures."""
    from pathlib import Path
    rom = Path(__file__).resolve().parents[2] / "FabStyle (Japan).3ds"
    if not rom.exists():
        pytest.skip("no local dump")
    written = fontpack.install_from_rom(rom, tmp_path)
    assert [p.parent.name for p in written] == ["textures", "textures"]
    assert [p.name for p in written] == list(fontpack.PACK_NAMES)
