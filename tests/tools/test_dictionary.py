"""Tests for the glossary file writer, on a synthetic two-entry file."""
import pytest

from fabstyle_tools import dictionary as d


def _raw(*texts: bytes) -> bytes:
    out = b""
    for t in texts:
        body = t + b"\0"
        out += body + bytes([d.FILL]) * (d.ROOM - len(body)) + b"\0\0"
    return out


def test_entry_written_and_filled():
    raw = _raw(b"one", b"two")
    out = d.apply(raw, [{"i": 1, "src": d.src_hash(b"two"), "en": "Two\nsecond line"}])
    assert len(out) == len(raw)
    assert d.entry_text(out, 1) == b"Two\nsecond line"
    assert d.entry_text(out, 0) == b"one"
    assert out[d.STRIDE + 16] == d.FILL and out[-2:] == b"\0\0"


def test_wrong_source_fails():
    with pytest.raises(d.DictionaryError, match="differs"):
        d.apply(_raw(b"one"), [{"i": 0, "src": d.src_hash(b"other"), "en": "x"}])


@pytest.mark.parametrize("en, why", [
    ("cafñ", "ASCII"),
    ("x" * (d.MAX_COLS + 1), "lines"),
    ("\n".join(["x"] * (d.MAX_LINES + 1)), "lines"),
    ("\n".join(["x" * d.MAX_COLS] * 6), "bytes"),
])
def test_english_that_does_not_fit_fails(en, why):
    with pytest.raises(d.DictionaryError, match=why):
        d.apply(_raw(b"one"), [{"i": 0, "src": d.src_hash(b"one"), "en": en}])


def test_entry_past_the_end_fails():
    with pytest.raises(d.DictionaryError, match="past the end"):
        d.apply(_raw(b"one"), [{"i": 3, "src": "0", "en": "x"}])


def test_order_sorts_and_groups_by_english_title():
    # word i is entry i: flag, tab, place in the order
    index = b"".join(w.to_bytes(2, "little") for w in (0x8000 | 5 << 10 | 1, 1 << 10 | 2, 0x8000 | 3 << 10 | 0))
    entries = [{"i": 0, "en": "Zebra\nx"}, {"i": 1, "en": "\"Apple\"\ny"}, {"i": 2, "en": "cat"}]
    out = [int.from_bytes(d.order(index, entries)[k:k + 2], "little") for k in (0, 2, 4)]
    assert out == [0x8000 | 10 << 10 | 2, 0 << 10 | 0, 0x8000 | 1 << 10 | 1]


def test_order_keeps_the_file_when_an_entry_has_no_english():
    index = (5).to_bytes(2, "little")
    assert d.order(index, []) == index
