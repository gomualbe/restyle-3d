import struct

from fabstyle_tools import blz


def _footer(total_len, hdr_len=8):
    return struct.pack("<II", total_len | (hdr_len << 24), 0)


def test_blz_literals_only():
    payload = b"ABCDEFGH"
    # backward stream: payload ascending, then flag byte (read first), then footer
    body = payload + b"\x00"
    stream = body + _footer(len(body) + 8)
    assert blz.decompress(stream) == b"ABCDEFGH"


def test_blz_backref():
    # items (read backward): lit C, lit B, lit A, backref(len=3, disp=3)
    # flag bits MSB first: 0,0,0,1 -> 0x10
    body = struct.pack("<H", 0) + b"ABC" + b"\x10"
    stream = body + _footer(len(body) + 8)
    assert blz.decompress(stream) == b"ABCABC"


def test_blz_raw_prefix_kept():
    body = b"ABCDEFGH" + b"\x00"
    stream = b"XYZ" + body + _footer(len(body) + 8)
    assert blz.decompress(stream) == b"XYZABCDEFGH"
