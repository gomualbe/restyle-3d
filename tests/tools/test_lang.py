"""The languages of the translation files, and the accented letters the font gets."""
import json
from pathlib import Path

import pytest

from fabstyle_tools import dictionary, english, fontpack, lang, msg, pica, tables

ROM = Path(__file__).resolve().parents[2] / "FabStyle (Japan).3ds"


def test_load_gives_any_language_under_en(tmp_path):
    p = tmp_path / "a.json"
    p.write_text(json.dumps({"strings": [{"i": 0, "it": "Sì", "tails": [{"at": 1, "it": "ì"}]}, {"i": 1, "en": "Yes"}]}),
                 encoding="utf-8")
    assert lang.load(p) == {"strings": [{"i": 0, "en": "Sì", "tails": [{"at": 1, "en": "ì"}]}, {"i": 1, "en": "Yes"}]}


def test_narrow():
    assert lang.narrow("Perché è così") == "Perch| @ cos<"
    assert lang.narrow("È qui") == "E' qui"
    assert lang.narrow("a < b #1") == "a < b #1"  # untouched without accents: English
    with pytest.raises(ValueError):
        lang.narrow("più #1")


def test_every_text_writer_takes_accents():
    assert msg.from_text("più{05}\nsì") == b"pi#\x05\ns<"
    raw = b"abc\0" + b"\xfd" * 4
    out = tables.apply(raw, [{"off": 0, "len": 8, "src": tables.src_hash(b"abc"), "en": "Città"}])
    assert out == b"Citt`\0\xfd\xfd"
    assert dictionary.sort_key("Età") == "eta"


def test_text_the_font_cannot_show_is_refused():
    with pytest.raises(tables.TableError):
        tables.narrow("ñ", 0)
    with pytest.raises(msg.MsgError):
        msg.from_text("ñ")


def test_a4_round_trip():
    px = bytes((x * 7 + y) % 16 * 17 for y in range(16) for x in range(16))
    assert fontpack.decode_a4(fontpack.encode_a4(px, 16, 16), 16, 16) == px


def test_accents_only_on_the_font_they_were_drawn_for():
    with pytest.raises(ValueError):
        fontpack.accented(b"GT1G" + bytes(64))


@pytest.mark.skipif(not ROM.exists(), reason="real ROM not available")
def test_accented_font_changes_only_the_stand_ins(tmp_path):
    g1t = english.read_romfs(ROM, {fontpack.FONT_PATH})[fontpack.FONT_PATH]
    new = fontpack.accented(g1t)
    assert len(new) == len(g1t)
    slots = {ord(c) - 0x20 for c in lang.ACCENTS.values()}
    for n, (old_t, new_t) in enumerate(zip(fontpack.g1t_textures(g1t), fontpack.g1t_textures(new))):
        w, h, cell = old_t[0], old_t[1], fontpack.CELLS[n]
        a, b = (fontpack.decode_a4(t[3], w, h) for t in (old_t, new_t))
        changed = {(h - 1 - i // w) // cell * (w // cell) + i % w // cell for i in range(w * h) if a[i] != b[i]}
        assert changed == slots
    names = [p.name for p in fontpack.write_pack(new, tmp_path, accents=True)]
    assert names == [t.pack_name() for t in pica.g1t_textures(new)]
    assert not set(names) & set(fontpack.PACK_NAMES)
