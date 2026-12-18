import struct

import pytest

from fabstyle_tools import codetext, tables

BASE = codetext.BASE


def field(code, off, size, en, **kw):
    return {"off": off, "len": size, "src": tables.src_hash(tables.field_text(code, off, size)), "en": en, **kw}


def ips_records(patch):
    """{offset: bytes} of an IPS patch."""
    assert patch[:5] == b"PATCH" and patch[-3:] == b"EOF"
    out, i = {}, 5
    while i < len(patch) - 3:
        off = int.from_bytes(patch[i:i + 3], "big")
        size = int.from_bytes(patch[i + 3:i + 5], "big")
        out[off] = patch[i + 5:i + 5 + size]
        i += 5 + size
    return out


def patched(code, patch):
    out = bytearray(code)
    for off, data in ips_records(patch).items():
        out[off:off + len(data)] = data
    return bytes(out)


def ptr(off):
    return struct.pack("<I", BASE + off)


def test_text_that_fits_stays_in_place():
    code = b"\1\2xyz\0\3"
    assert codetext.pack(code, [field(code, 2, 4, "Hi")], area=(0, 0)) == b"PATCH" + b"\0\0\2\0\4Hi\0\0" + b"EOF"


def test_long_text_moves_to_room_left_by_a_short_one_and_its_pointer_follows():
    # 0: "abcdefgh\0" (room for "A\0" leaves 7 free bytes), 12: "xy\0\0", 16: pointer table
    code = b"abcdefgh\0\0\0\0" + b"xy\0\0" + ptr(12) + ptr(0)
    out = patched(code, codetext.pack(code, [field(code, 0, 12, "A"), field(code, 12, 4, "Longer")], area=(16, 24)))
    new = struct.unpack_from("<I", out, 16)[0] - BASE
    assert out[new:new + 7] == b"Longer\0"
    a = struct.unpack_from("<I", out, 20)[0] - BASE
    assert out[a:a + 2] == b"A\0"


def test_pointer_into_the_middle_needs_a_tail():
    code = b"abcdefgh\0\0\0\0" + ptr(4)
    with pytest.raises(tables.TableError, match=r"\+4"):
        codetext.pack(code, [field(code, 0, 12, "Abcd")], area=(12, 16))


def test_tail_gets_its_own_english():
    code = b"abcdefgh" + bytes(12) + ptr(0) + ptr(4)
    out = patched(code, codetext.pack(code, [field(code, 0, 20, "Rich", tails=[{"at": 4, "en": "Casual"}])],
                                      area=(20, 28)))
    rich = struct.unpack_from("<I", out, 20)[0] - BASE
    assert out[rich:rich + 5] == b"Rich\0"
    tail = struct.unpack_from("<I", out, 24)[0] - BASE
    assert out[tail:tail + 7] == b"Casual\0"


def test_text_read_by_the_program_itself_cannot_move():
    code = ptr(8) + b"\0" * 4 + b"xy\0\0" + b"abcdefgh\0\0\0\0"
    with pytest.raises(tables.TableError, match="cannot move"):
        codetext.pack(code, [field(code, 8, 4, "Longer"), field(code, 12, 12, "A")], area=(0, 0))


def test_no_room_is_an_error():
    code = b"xy\0\0" + ptr(0)
    with pytest.raises(tables.TableError, match="room"):
        codetext.pack(code, [field(code, 0, 4, "Much longer")], area=(4, 8))


def test_tail_shares_the_ending_of_the_english():
    code = b"abcdefgh" + bytes(4) + ptr(0) + ptr(4)
    out = patched(code, codetext.pack(code, [field(code, 0, 12, "Rich Casual", tails=[{"at": 4, "en": "Casual"}])],
                                      area=(12, 20)))
    rich = struct.unpack_from("<I", out, 12)[0] - BASE
    assert out[rich:rich + 12] == b"Rich Casual\0"
    assert struct.unpack_from("<I", out, 16)[0] == BASE + rich + 5
