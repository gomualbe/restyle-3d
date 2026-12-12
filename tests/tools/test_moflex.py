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
    fr = moflex.frames(moflex.parse(f))
    assert moflex.frames(moflex.parse(new)) == {0: fr[0], 1: fr[2]}


def test_fix_is_idempotent():
    new = moflex.fix_bytes(make_fixed())
    assert moflex.fix_bytes(new) == new


def test_frames_split_across_sub_blocks():
    new = moflex.fix_bytes(make_fixed())
    assert moflex.frames(moflex.parse(new))[0][2][1] == b"\x44" * 4000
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
    with pytest.raises(moflex.ParseError):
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

    fr = moflex.frames(moflex.parse(data))
    assert moflex.frames(moflex.parse(new)) == {0: fr[0], 1: fr[2]}


@pytest.mark.skipif(not ORIG.is_file(), reason="original assets not extracted")
def test_real_original_movie_needs_no_fix():
    assert not moflex.needs_fix(ORIG.read_bytes())


def test_varint_round_trip():
    for v in [0, 1, 127, 128, 300, 16383, 16384, (1 << 21) - 1, 1 << 21, (1 << 29) - 1]:
        enc = moflex.enc_varint(v)
        assert moflex.read_varint(enc, 0) == (v, len(enc))


def test_enc_varint_rejects_out_of_range():
    with pytest.raises(ValueError):
        moflex.enc_varint(1 << 29)
    with pytest.raises(ValueError):
        moflex.enc_varint(-1)


def test_no_header_first_raises():
    with pytest.raises(moflex.ParseError):
        moflex.parse(b"\x08" + b"\x01" * 50)


def test_packet_past_block_raises():
    data = bytearray(make_fixed())
    data[12:14] = (63).to_bytes(2, "big")
    with pytest.raises(moflex.ParseError):
        moflex.parse(bytes(data))


def test_truncated_raises():
    with pytest.raises(moflex.ParseError):
        moflex.parse(make_fixed()[:60])


def test_output_sub_blocks_bounded():
    new = moflex.fix_bytes(make_fixed())
    assert all(b.size <= moflex.SUB for b in moflex.parse(new))


def test_headers_mid_stream():
    data = make_fixed() + make_fixed()
    f = moflex.frames(moflex.parse(data))
    new = moflex.fix_bytes(data)
    blocks = moflex.parse(new)
    assert sum(1 for b in blocks if b.head) == 2
    assert moflex.frames(blocks) == {0: f[0], 1: f[2]}


def test_header_without_packets_kept():
    data = make_fixed(spec=[]) + make_fixed()
    new = moflex.fix_bytes(data)
    assert sum(1 for b in moflex.parse(new) if b.head) == 2


def test_fixed_layout_without_data_stream():
    descs = bytes([3, 13, 0, 0, 0, 0x3C, 0, 1, 1, 0x90, 0, 0xF0, 1, 1, 0]) + bytes([2, 6, 1, 2, 0, 0x7C, 0xFF, 1]) + b"\x00\x00"
    # hand fix: the header shares its 4096-byte block with the first packet, size field 4095
    head = b"\x4c\x32\xaa\xab" + (0).to_bytes(8, "big") + (4095).to_bytes(2, "big") + descs
    blocks = []
    for pre, idx, ts, payload in ((head, 0, 0, b"A" * 100), (b"", 1, 5, b"B" * 3000)):
        blk = pre + b"\x08" + enc_packet(Packet(idx, 1, (1, 0, 0, 1, ts), payload), idx)
        blocks.append(blk.ljust(moflex.SUB, b"\x00"))
    data = b"".join(blocks)
    assert moflex.needs_fix(data)
    new = moflex.fix_bytes(data)
    f = moflex.frames(moflex.parse(data))
    assert moflex.frames(moflex.parse(new)) == f
    assert not moflex.needs_fix(new)


def test_flags_bit1_extra_bytes_kept():
    flags = b"\x0a\x12\x34"
    fixed = make_fixed()
    # hand fix: widen each block's flags byte in place and trim padding so blocks stay 4096 bytes
    chunks = []
    for off in range(0, len(fixed), moflex.SUB):
        chunk = fixed[off:off + moflex.SUB]
        pos = 14 + len(DESCS) if off == 0 else 0
        assert chunk[pos] == 0x08
        chunks.append((chunk[:pos] + flags + chunk[pos + 1:])[:moflex.SUB])
    data = b"".join(chunks)
    f = moflex.frames(moflex.parse(fixed))
    new = moflex.fix_bytes(data)
    blocks = moflex.parse(new)
    assert all(len(b.flags) == 3 and b.flags[1:] == b"\x12\x34" for b in blocks)
    assert moflex.frames(blocks) == {0: f[0], 1: f[2]}


def test_fix_movies_progress(tmp_path):
    movie = tmp_path / "Movie"
    movie.mkdir()
    (movie / "A.moflex").write_bytes(make_fixed())
    (movie / "B.moflex").write_bytes(make_fixed())
    calls = []
    moflex.fix_movies(tmp_path, lambda i, n, name: calls.append((i, n, name)))
    assert calls == [(0, 2, "A.moflex"), (1, 2, "B.moflex"), (2, 2, "")]
