"""Tests for the fixed-field table writer, on a synthetic table."""
import json
from pathlib import Path

import pytest

from fabstyle_tools import tables as t

ROM = Path(__file__).resolve().parents[2] / "FabStyle (Japan).3ds"

RAW = b"\x01\x02" + b"abc\0" + b"\xfd" * 4 + b"wxyz" + b"\x09"  # fields at 2 (+8) and 10 (+4, full)


def test_fields_written_and_filled():
    out = t.apply(RAW, [{"off": 2, "len": 8, "src": t.src_hash(b"abc"), "en": "Tee"},
                        {"off": 10, "len": 4, "src": t.src_hash(b"wxyz"), "en": "Cap"}])
    assert out == b"\x01\x02" + b"Tee\0" + b"\xfd" * 4 + b"Cap\0" + b"\x09"


def test_wrong_source_fails():
    with pytest.raises(t.TableError, match="differs"):
        t.apply(RAW, [{"off": 2, "len": 8, "src": t.src_hash(b"abd"), "en": "x"}])


@pytest.mark.parametrize("en, why", [("x" * 8, "over 7"), ("tñ", "ASCII")])
def test_english_that_does_not_fit_fails(en, why):
    with pytest.raises(t.TableError, match=why):
        t.apply(RAW, [{"off": 2, "len": 8, "src": t.src_hash(b"abc"), "en": en}])


def test_field_outside_the_file_fails():
    with pytest.raises(t.TableError, match="outside"):
        t.apply(RAW, [{"off": 12, "len": 8, "src": "0", "en": "x"}])


@pytest.mark.skipif(not ROM.exists(), reason="real ROM not available")
def test_no_field_starts_on_a_data_byte():
    """In two tables the byte before a name can look like a letter; it is data and stays out of the text."""
    from fabstyle_tools import english
    files = [json.loads(p.read_text(encoding="utf-8"))
             for p in (english.default_translations() / "gamedata").glob("*.json")]
    raws = english.read_romfs(ROM, {"/GameData/" + f["file"] for f in files})
    for f in files:
        raw = raws["/GameData/" + f["file"]]
        for x in f["fields"]:
            text = t.field_text(raw, x["off"], x["len"])
            assert text[0] >= 0x80 or text.isascii(), (f["file"], x["off"])
