"""Tests for the English builder: synthetic dump files, and the real dump when present."""
import json
from pathlib import Path

import pytest

from fabstyle_tools import codetext, dictionary, english, fontpack, msg, persondata, tables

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
    assert (title / "romfs" / "GameData" / "itemdata.bin").is_file()
    assert (title / codetext.FILE).read_bytes()[:5] == b"PATCH"
    names = {p.name for p in (title / "textures").iterdir()}
    labels = json.loads((english.default_translations() / "ui" / "buttons.json").read_text(encoding="utf-8"))
    assert set(fontpack.PACK_NAMES) <= names
    pictures = json.loads((english.default_translations() / "ui" / "labels.json").read_text())["textures"]
    # a picture stored twice in the game is drawn once
    # and the month names: the date window's strip and twelve pictures for the month screen
    assert len(names) == len(fontpack.PACK_NAMES) + len(labels["buttons"]) + len({t["src"] for t in pictures}) + 13
    assert (title / "romfs" / "UI" / "DateWindow.g1t").is_file()
    assert (title / "romfs" / "MyRoom" / "StartMonth.g1t").is_file()


def test_button_mismatch_fails_and_leaves_nothing(dump, tmp_path, monkeypatch):
    tr, mods, _ = dump
    (tr / "ui").mkdir()
    (tr / "ui" / "buttons.json").write_text(json.dumps({"buttons": [
        {"file": "/UI/uibutton.g1t", "index": 0, "src": "0" * 16, "en": "OK"}]}), encoding="utf-8")
    real = english.read_romfs
    monkeypatch.setattr(english, "read_romfs", lambda rom, paths: {
        **real(rom, paths - {"/UI/uibutton.g1t"}), "/UI/uibutton.g1t": b"not a g1t"})
    with pytest.raises(english.EnglishError, match="buttons"):
        english.build(tmp_path / "g.3ds", tr, mods)
    assert not (mods / english.TITLE).exists()


def test_glossary_applied(dump, tmp_path, monkeypatch):
    tr, mods, seen = dump
    raw = b"term" + b"\0" + bytes([dictionary.FILL]) * (dictionary.ROOM - 5) + b"\0\0"
    real_read = english.read_romfs

    def read(rom, paths):
        files = real_read(rom, paths - {dictionary.PATH, dictionary.INDEX_PATH})
        files[dictionary.PATH] = raw
        files[dictionary.INDEX_PATH] = (5 << 10 | 0).to_bytes(2, "little")
        return files

    monkeypatch.setattr(english, "read_romfs", read)
    (tr / "dictionary.json").write_text(json.dumps({"file": "dictionarystrdata.bin", "entries": [
        {"i": 0, "src": dictionary.src_hash(b"term"), "en": "Term\nmeaning"}]}), encoding="utf-8")
    english.build(Path("rom.3ds"), tr, mods)
    out = mods / english.TITLE / "romfs" / "GameData" / "dictionarystrdata.bin"
    assert dictionary.entry_text(out.read_bytes(), 0) == b"Term\nmeaning"
    # "Term" sorts under the T-Z tab, the last
    assert (out.parent / "dictionarydata.bin").read_bytes() == (10 << 10).to_bytes(2, "little")


def test_tables_and_program_strings_applied(dump, tmp_path, monkeypatch):
    tr, mods, _ = dump
    table = b"\x07" + b"abc\0" + b"\xfd" * 4
    code = b"\x01\x02" + b"xyz\0" + b"\x03"
    real_read = english.read_romfs
    monkeypatch.setattr(english, "read_romfs",
                        lambda rom, paths: {**real_read(rom, paths - {"/GameData/t.bin"}), "/GameData/t.bin": table})
    monkeypatch.setattr(english, "read_code", lambda rom: code)
    (tr / "gamedata").mkdir()
    (tr / "gamedata" / "t.json").write_text(json.dumps({"file": "t.bin", "fields": [
        {"off": 1, "len": 8, "src": tables.src_hash(b"abc"), "en": "Tee"}]}), encoding="utf-8")
    (tr / "code.json").write_text(json.dumps({"fields": [
        {"off": 2, "len": 4, "src": tables.src_hash(b"xyz"), "en": "Hi"}]}), encoding="utf-8")
    english.build(Path("rom.3ds"), tr, mods)
    title = mods / english.TITLE
    assert (title / "romfs" / "GameData" / "t.bin").read_bytes() == b"\x07Tee\0" + b"\xfd" * 4
    assert (title / codetext.FILE).read_bytes() == b"PATCH" + b"\0\0\2\0\4Hi\0\0" + b"EOF"


def test_subtitles_copied(dump, tmp_path):
    tr, mods, _ = dump
    (tr / "subtitles").mkdir()
    (tr / "subtitles" / "EV01.srt").write_text("1\n00:00:01,000 --> 00:00:02,000\nHi\n", encoding="ascii")
    (tr / "subtitles" / "notes.txt").write_text("not a subtitle", encoding="ascii")
    english.build(tmp_path / "g.3ds", tr, mods)
    subs = mods / english.TITLE / "subtitles"
    assert sorted(p.name for p in subs.iterdir()) == ["EV01.srt"]
    assert (subs / "EV01.srt").read_text(encoding="ascii").endswith("Hi\n")


def test_shipped_subtitles_are_plain_ascii_srt():
    subs = sorted((english.default_translations() / "subtitles").glob("*.srt"))
    assert subs
    for p in subs:
        text = p.read_bytes().decode("ascii")
        assert "-->" in text, p.name
