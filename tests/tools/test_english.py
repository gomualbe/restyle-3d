"""Tests for the English builder: synthetic dump files, and the real dump when present."""
import json
from pathlib import Path

import pytest

from fabstyle_tools import english, fontpack, msg, persondata

REPO = Path(__file__).resolve().parents[2]


def _person_bin() -> bytes:
    """One record: a 13-byte name field at 0x80 holding b'abc'."""
    raw = bytearray(b"\0" * (persondata.FIRST + persondata.STRIDE))
    raw[0x80:0x80 + 4] = b"abc\0"
    return bytes(raw)


@pytest.fixture
def dump(tmp_path, monkeypatch):
    """Synthetic dump files plus matching translations; returns (translations, mods, files)."""
    files = {
        "/Msg/a.dat": msg.build([b"one", b"two"]),
        "/Msg/b.dat": msg.build([b"three"]),
        english.PERSONDATA: _person_bin(),
        fontpack.FONT_PATH: b"not the real font",
    }
    tr = tmp_path / "tr"
    (tr / "msg").mkdir(parents=True)
    (tr / "msg" / "a.json").write_text(json.dumps({"file": "a.dat", "strings": [
        {"i": 1, "src": msg.src_hash(b"two"), "en": "Two!"}]}), encoding="utf-8")
    (tr / "msg" / "b.json").write_text(json.dumps({"file": "b.dat", "strings": [
        {"i": 0, "src": msg.src_hash(b"three"), "en": "Three"}]}), encoding="utf-8")
    (tr / "persondata.json").write_text(json.dumps({"file": "persondata.bin", "fields": [
        {"off": "0x80", "src": persondata.src_hash(b"abc"), "en": "Meg"}]}), encoding="utf-8")
    seen = {}

    def fake_read(rom, paths):
        seen["paths"] = set(paths)
        return {p: files[p] for p in paths}

    monkeypatch.setattr(english, "read_romfs", fake_read)
    return tr, tmp_path / "mods", seen


def test_english_applied(dump, tmp_path):
    tr, mods, seen = dump
    english.build(tmp_path / "g.3ds", tr, mods)
    out = mods / english.TITLE / "romfs"
    assert msg.parse((out / "Msg" / "a.dat").read_bytes()) == [b"one", b"Two!"]
    assert msg.parse((out / "Msg" / "b.dat").read_bytes()) == [b"Three"]
    assert persondata.field_text((out / "GameData" / "persondata.bin").read_bytes(), 0x80) == b"Meg"
    assert seen["paths"] == {"/Msg/a.dat", "/Msg/b.dat", english.PERSONDATA, fontpack.FONT_PATH}


def test_wrong_src_fails_and_leaves_nothing(dump, tmp_path):
    tr, mods, _ = dump
    (tr / "msg" / "b.json").write_text(json.dumps({"file": "b.dat", "strings": [
        {"i": 0, "src": "00000000", "en": "Three"}]}), encoding="utf-8")
    with pytest.raises(english.EnglishError, match="b.dat string 0"):
        english.build(tmp_path / "g.3ds", tr, mods)
    assert not (mods / english.TITLE).exists()


def test_missing_string_index_fails(dump, tmp_path):
    tr, mods, _ = dump
    (tr / "msg" / "b.json").write_text(json.dumps({"file": "b.dat", "strings": [
        {"i": 5, "src": "00000000", "en": "x"}]}), encoding="utf-8")
    with pytest.raises(english.EnglishError, match="string 5"):
        english.build(tmp_path / "g.3ds", tr, mods)


def test_wrong_name_fails_and_leaves_nothing(dump, tmp_path):
    tr, mods, _ = dump
    (tr / "persondata.json").write_text(json.dumps({"file": "persondata.bin", "fields": [
        {"off": "0x80", "src": "00000000", "en": "Meg"}]}), encoding="utf-8")
    with pytest.raises(english.EnglishError, match="persondata.bin"):
        english.build(tmp_path / "g.3ds", tr, mods)
    assert not (mods / english.TITLE).exists()


def test_leftover_files_are_removed(dump, tmp_path):
    """Files from an older English (e.g. the v0.3 patch's exefs and movies) do not survive."""
    tr, mods, _ = dump
    old = mods / english.TITLE / "exefs" / "code.ips"
    old.parent.mkdir(parents=True)
    old.write_bytes(b"PATCH")
    english.build(tmp_path / "g.3ds", tr, mods)
    assert not old.exists()
    assert (mods / english.TITLE / "romfs" / "Msg" / "a.dat").exists()


def test_shipped_translations_are_found():
    tr = english.default_translations()
    assert (tr / "persondata.json").is_file()
    assert len(list((tr / "msg").glob("*.json"))) > 100


def test_real_dump(tmp_path):
    rom = REPO / "FabStyle (Japan).3ds"
    if not rom.exists():
        pytest.skip("real ROM not available")
    mods = tmp_path / "mods"
    english.build(rom, english.default_translations(), mods)
    title = mods / english.TITLE
    assert len(list((title / "romfs" / "Msg").glob("*.dat"))) == len(
        list((english.default_translations() / "msg").glob("*.json")))
    assert (title / "romfs" / "GameData" / "persondata.bin").is_file()
    assert sorted(p.name for p in (title / "textures").iterdir()) == sorted(fontpack.PACK_NAMES)
