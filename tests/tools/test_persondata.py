"""Tests for the character name file."""
import json
from pathlib import Path

import pytest

from fabstyle_tools import msg, persondata as pd

REPO = Path(__file__).resolve().parents[2]


def record(name: bytes, title: bytes) -> bytes:
    """One 0xB0 record with these name and title strings."""
    def field(s, n):
        return s + b"\0" + b"\xfd" * (n - len(s) - 1)
    return (field(name, pd.NAME_LEN) + field(title, pd.TITLE_LEN)).ljust(pd.STRIDE, b"\0")


def sample() -> bytes:
    return bytes(pd.FIRST) + record(b"\x83\x41", b"\x83\x49") + record(b"AB", b"CD")


def test_apply_replaces_name_and_title_and_keeps_size():
    raw = sample()
    fields = [{"off": "0x80", "src": pd.src_hash(b"\x83\x41"), "en": "Arisa"},
              {"off": "0x8d", "src": pd.src_hash(b"\x83\x49"), "en": "Former Shop Owner"}]
    out = pd.apply(raw, fields)
    assert len(out) == len(raw)
    assert pd.field_text(out, 0x80) == b"Arisa" and pd.field_text(out, 0x8D) == b"Former Shop Owner"
    assert out[0x80 + 6:0x80 + pd.NAME_LEN] == b"\xfd" * 7
    assert out[0x130:] == raw[0x130:]


def test_apply_rejects_a_changed_source():
    with pytest.raises(pd.PersonError):
        pd.apply(sample(), [{"off": "0x80", "src": "00000000", "en": "Arisa"}])


def test_apply_rejects_text_too_long_for_the_field():
    with pytest.raises(pd.PersonError):
        pd.apply(sample(), [{"off": "0x80", "src": pd.src_hash(b"\x83\x41"), "en": "A" * 13}])


def test_apply_rejects_an_offset_inside_a_field():
    with pytest.raises(pd.PersonError):
        pd.apply(sample(), [{"off": "0x81", "src": "00000000", "en": "x"}])


def test_translation_file_has_no_japanese_and_fits():
    data = json.loads((REPO / "translations" / "en" / "persondata.json").read_text(encoding="utf-8"))
    for f in data["fields"]:
        assert not msg.has_japanese(f["en"]) and f["en"].isascii()
        assert len(f["en"]) < pd.field_len(int(f["off"], 16))


def test_translation_applies_to_the_game_file():
    src = REPO / "original_assets" / "romfs" / "GameData" / "persondata.bin"
    if not src.exists():
        pytest.skip("no extracted game files")
    data = json.loads((REPO / "translations" / "en" / "persondata.json").read_text(encoding="utf-8"))
    out = pd.apply(src.read_bytes(), data["fields"])
    assert pd.field_text(out, 0x600) == b"Arisa"


def test_rerank_orders_the_list_by_english_name():
    raw = bytearray(pd.FIRST + 3 * pd.STRIDE)
    for k, place in enumerate((0, 1, 2)):
        raw[pd.FIRST + k * pd.STRIDE + pd.RANK] = place
    fields = [{"off": hex(pd.FIRST), "en": "zoe"}, {"off": hex(pd.FIRST + pd.STRIDE), "en": "Amy"}]
    out = pd.rerank(bytes(raw), fields)
    assert [out[pd.FIRST + k * pd.STRIDE + pd.RANK] for k in range(3)] == [1, 0, 2]
