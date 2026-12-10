import pytest

from fabstyle_tools import ips


def test_ips_basic():
    patch = b"PATCH" + bytes([0, 0, 2, 0, 2]) + b"\xAA\xBB" + b"EOF"
    assert ips.apply(b"\0" * 8, patch) == b"\0\0\xAA\xBB\0\0\0\0"


def test_ips_rle():
    patch = b"PATCH" + bytes([0, 0, 1, 0, 0, 0, 3, 0x11]) + b"EOF"
    assert ips.apply(b"\0" * 6, patch) == b"\0\x11\x11\x11\0\0"


def test_ips_extends():
    patch = b"PATCH" + bytes([0, 0, 6, 0, 2]) + b"\x01\x02" + b"EOF"
    assert ips.apply(b"\xff" * 4, patch) == b"\xff\xff\xff\xff\0\0\x01\x02"


def test_ips_ignores_trailer_after_eof():
    patch = b"PATCH" + bytes([0, 0, 0, 0, 1]) + b"\x09" + b"EOF" + b"\0\0\4"
    assert ips.apply(b"\0" * 8, patch) == b"\x09" + b"\0" * 7


@pytest.mark.parametrize("patch", [
    b"PATC" + b"EOF",
    b"NOPEXEOF",
    b"PATCH" + bytes([0, 0, 0, 0, 1]) + b"\x09",
    b"PATCH",
])
def test_ips_malformed(patch):
    with pytest.raises(ValueError):
        ips.apply(b"\0" * 8, patch)
