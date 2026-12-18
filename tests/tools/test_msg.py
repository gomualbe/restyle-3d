import hashlib
import struct
from pathlib import Path

import pytest

from fabstyle_tools import msg


def test_build_parse_roundtrip():
    """build(parse(x)) == x for a hand-made file of 3 strings."""
    s0, s1, s2 = b"Hello", b"World", b"Test"
    data = struct.pack("<HHHH", 3, 8, 13, 18) + s0 + s1 + s2
    parsed = msg.parse(data)
    assert parsed == [s0, s1, s2]
    assert msg.build(parsed) == data


def test_parse_raises_on_1_byte_input():
    with pytest.raises(msg.MsgError):
        msg.parse(b"\x00")


def test_parse_raises_on_first_offset_not_2_plus_2N():
    data = struct.pack("<HHH", 2, 10, 12) + b"AB" + b"CD"
    with pytest.raises(msg.MsgError):
        msg.parse(data)


def test_parse_raises_on_decreasing_offsets():
    data = struct.pack("<HHH", 2, 6, 5) + b"ABCD"
    with pytest.raises(msg.MsgError):
        msg.parse(data)


def test_parse_raises_on_offset_past_end():
    data = struct.pack("<HHH", 2, 6, 100) + b"0123456789"
    with pytest.raises(msg.MsgError):
        msg.parse(data)


def test_build_raises_when_total_exceeds_65535():
    with pytest.raises(msg.MsgError):
        msg.build([b"A" * 70000])


def test_to_text_kana_modes():
    raw = bytes.fromhex("babacfc3dec91b4bbe1b48815b05")
    assert msg.to_text(raw) == "ここまでの{1B4B}セ{1B48}ー{05}"


def test_to_text_newline_and_control():
    assert msg.to_text(b"A\nB\x05") == "A\nB{05}"


def test_from_text_basic():
    assert msg.from_text("Save?{05}\nOK{1B4B}") == b"Save?\x05\nOK\x1b\x4b"


def test_from_text_raises_on_emoji():
    with pytest.raises(msg.MsgError):
        msg.from_text("Hello \U0001F600")


def test_placeholders_extraction():
    assert msg.placeholders("A{1B4B}b{05}") == ["{1B4B}", "{05}"]


def test_has_japanese():
    assert msg.has_japanese("Save") is False
    assert msg.has_japanese("セーブ") is True
    assert msg.has_japanese("設定") is True


def test_src_hash():
    assert msg.src_hash(b"abc") == hashlib.sha1(b"abc").hexdigest()[:8] == "a9993e36"


_MSG_DIR = Path(__file__).parents[2] / "original_assets" / "romfs" / "Msg"


@pytest.mark.skipif(not _MSG_DIR.exists(), reason="original_assets/romfs/Msg not found")
class TestMsgRoundTrip:
    def test_all_dat_files_roundtrip(self):
        """Every *.dat file round-trips through parse/build byte-identical."""
        for dat_path in sorted(_MSG_DIR.glob("*.dat")):
            raw = dat_path.read_bytes()
            assert msg.build(msg.parse(raw)) == raw, dat_path.name

    def test_ascii_strings_from_text_to_text_roundtrip(self):
        """Every string with no Japanese satisfies from_text(to_text(raw)) == raw."""
        for dat_path in sorted(_MSG_DIR.glob("*.dat")):
            for i, s in enumerate(msg.parse(dat_path.read_bytes())):
                text = msg.to_text(s)
                if not msg.has_japanese(text):
                    assert msg.from_text(text) == s, (i, dat_path.name)
