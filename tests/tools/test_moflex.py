"""Tests for the English-patch movie fix (written by qwen4-35b-a3b)."""
from pathlib import Path

import pytest

from fabstyle_tools import moflex
from fabstyle_tools.moflex import Packet, enc_packet

DESCS = bytes([3, 13, 0, 0, 0, 0x3C, 0, 1, 1, 0x90, 0, 0xF0, 1, 1, 0]) + bytes([4, 2, 1, 0]) + bytes([2, 6, 2, 2, 0, 0x7C, 0xFF, 1]) + b"\x00\x00"
SPEC = [(0, bytes(range(256)) * 3), (2, b"\x11" * 2048), (0, b"\x22" * 3900), (2, b"\x33" * 3000), (0, b"\x44" * 4000), (2, b"\x55" * 7)]


def make_fixed(spec=SPEC):
    """Fixed 4096-byte block layout like the patch: one packet per block."""
    out = bytearray()
    head = b"\x4c\x32\xaa\xab" + (1).to_bytes(8, "big") + (4095).to_bytes(2, "big") + DESCS
    blocks = [head + b"\x08" + enc_packet(Packet(1, 1, (1, 0, 0, 1, 0), b"I" * 40), 1)]
    for i, (idx, payload) in enumerate(spec):
        blocks.append(b"\x08" + enc_packet(Packet(idx, 1, (1, 0, 0, 1, 1000 * i), payload), idx))
    for b in blocks:
        assert len(b) <= 4096
        out += b + bytes(4096 - len(b))
    return bytes(out)


def test_fixed_needs_fix():
    f = make_fixed()
    assert moflex.needs_fix(f)
    assert any(t == 4 for t, _ in moflex.parse(f)[0].descs)


def test_fix_drops_data_stream_and_keeps_frames():
    f = make_fixed()
    new = moflex.fix_bytes(f)
    assert not moflex.needs_fix(new)
    blocks = moflex.parse(new)
    assert all(b.flags[0] & 1 for b in blocks)
    assert all(t != 4 for b in blocks for t, _ in b.descs)
    assert sorted(pl[0] for _, pl in blocks[0].descs) == [0, 1]
    fr = moflex.frames(f)
    assert moflex.frames(new) == {0: fr[0], 1: fr[2]}


def test_fix_is_idempotent():
    new = moflex.fix_bytes(make_fixed())
    assert moflex.fix_bytes(new) == new


def test_frames_split_across_sub_blocks():
    new = moflex.fix_bytes(make_fixed())
    assert moflex.frames(new)[0][2][1] == b"\x44" * 4000
    assert any(not p.eof for b in moflex.parse(new) for p in b.packets)


REPO = Path(__file__).resolve().parents[2]


def test_fix_movies_fixes_only_patch_layout(tmp_path):
    movie = tmp_path / "romfs" / "Movie"
    movie.mkdir(parents=True)
    fixed = make_fixed()
    seq = moflex.fix_bytes(fixed)

    (movie / "A.moflex").write_bytes(fixed)
    (movie / "B.moflex").write_bytes(seq)
    (movie / "C.bin").write_bytes(fixed)

    assert moflex.fix_movies(tmp_path / "romfs") == 1
    assert (movie / "A.moflex").read_bytes() == seq
    assert (movie / "B.moflex").read_bytes() == seq
    assert (movie / "C.bin").read_bytes() == fixed
    assert not list(movie.glob("*.tmp"))

    assert moflex.fix_movies(tmp_path / "romfs") == 0


def test_fix_movies_without_movie_dir(tmp_path):
    assert moflex.fix_movies(tmp_path) == 0


def test_garbage_raises():
    with pytest.raises((moflex.ParseError, IndexError)):
        moflex.fix_bytes(b"\x4c\x32" + b"\xff" * 20)


REAL = REPO / "mods" / "0004000000071D00" / "romfs" / "Movie" / "3DS_FAB_OP.moflex"
ORIG = REPO / "original_assets" / "romfs" / "Movie" / "3DS_FAB_OP.moflex"


@pytest.mark.skipif(not REAL.is_file(), reason="English patch not present")
def test_real_patch_movie():
    data = REAL.read_bytes()
    if not moflex.needs_fix(data):
        pytest.skip("already fixed")

    new = moflex.fix_bytes(data)
    assert not moflex.needs_fix(new)

    fr = moflex.frames(data)
    assert moflex.frames(new) == {0: fr[0], 1: fr[2]}


@pytest.mark.skipif(not ORIG.is_file(), reason="original assets not extracted")
def test_real_original_movie_needs_no_fix():
    assert not moflex.needs_fix(ORIG.read_bytes())
