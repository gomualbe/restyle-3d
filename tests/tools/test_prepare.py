"""Tests for the prepare command (written by qwen4-35b-a3b)."""
from pathlib import Path

import pytest

from fabstyle_tools import build, english, extract


def run(capsys, *argv):
    """Run the CLI with argv and return its exit code plus output lines."""
    rc = build.main(list(argv))
    return (rc, capsys.readouterr().out.splitlines())


@pytest.fixture
def ok_dump(monkeypatch):
    """Accept every dump so tests never touch a real ROM."""
    monkeypatch.setattr(extract, "check_dump", lambda rom: None)
    calls = []
    monkeypatch.setattr(english, "build", lambda rom, tr, mods, emit, language: calls.append((rom, tr, mods)))
    return calls


def test_prepare_japanese_writes_marker_and_removes_mods(tmp_path, ok_dump, capsys):
    """A plain prepare writes the jp marker and drops the title's mods."""
    (tmp_path / "d" / "mods" / build.TITLE).mkdir(parents=True)
    (tmp_path / "d" / "mods" / build.TITLE / "x").write_text("junk", encoding="utf-8")
    rc, _ = run(capsys, "prepare", "--rom", str(tmp_path / "g.3ds"), "--data", str(tmp_path / "d"))
    assert rc == 0
    assert (tmp_path / "d" / build.PREPARED).read_text(encoding="utf-8") == "jp\n"
    assert not (tmp_path / "d" / "mods" / build.TITLE).exists()


def test_prepare_bad_dump_wrong_input(tmp_path, monkeypatch, capsys):
    """An encrypted dump exits with code 2 and leaves no marker."""

    def boom(rom):
        raise ValueError("encrypted dump: decrypt it and try again")

    monkeypatch.setattr(extract, "check_dump", boom)
    rc, lines = run(capsys, "prepare", "--rom", str(tmp_path / "g.3ds"), "--data", str(tmp_path / "d"))
    assert rc == 2
    assert lines[-1] == "wrong-input game encrypted dump: decrypt it and try again"
    assert not (tmp_path / "d" / build.PREPARED).exists()


def test_check_dump_rejects_cia_extension(tmp_path):
    """A .cia file is rejected before anything is parsed."""
    f = tmp_path / "g.cia"
    f.write_bytes(b"x")
    with pytest.raises(ValueError, match="unsupported file type"):
        extract.check_dump(f)


def test_check_dump_real_rom():
    """The local Japanese dump passes validation when present."""
    REPO = Path(__file__).resolve().parents[2]
    rom = REPO / "FabStyle (Japan).3ds"
    if not rom.exists():
        pytest.skip("real ROM not available")
    extract.check_dump(rom)


def test_prepare_wrong_input_with_non_ascii_path_exits_2(tmp_path, monkeypatch, capsys):
    rom = tmp_path / "ファブ.3ds"

    def fake_check_dump(dump_path):
        raise ValueError(f"cannot read dump: {dump_path}")

    monkeypatch.setattr(extract, "check_dump", fake_check_dump)

    rc, lines = run(capsys, "prepare", "--rom", str(rom), "--data", str(tmp_path / "d"))

    assert rc == 2
    assert any(l.startswith("wrong-input game ") and "ファブ" in l for l in lines)


def test_prepare_english_builds_into_mods(tmp_path, ok_dump, capsys):
    """--english runs the English builder on the dump and writes the en marker."""
    rc, _ = run(capsys, "prepare", "--rom", str(tmp_path / "g.3ds"), "--data", str(tmp_path / "d"), "--english")
    assert rc == 0
    assert ok_dump == [(tmp_path / "g.3ds", english.default_translations(), tmp_path / "d" / "mods")]
    assert (tmp_path / "d" / build.PREPARED).read_text(encoding="utf-8") == "en\n"


def test_prepare_japanese_does_not_build_english(tmp_path, ok_dump, capsys):
    rc, _ = run(capsys, "prepare", "--rom", str(tmp_path / "g.3ds"), "--data", str(tmp_path / "d"))
    assert rc == 0
    assert ok_dump == []


def test_prepare_english_mismatch_exits_1_without_marker(tmp_path, ok_dump, capsys, monkeypatch):
    """A dump of another revision fails cleanly: exit 1, no marker, a clear message."""
    (tmp_path / "d").mkdir(parents=True)
    (tmp_path / "d" / build.PREPARED).write_text("en\n", encoding="utf-8")

    def boom(rom, tr, mods, emit, language):
        raise english.EnglishError("a.dat string 3 differs from the text it was translated from")

    monkeypatch.setattr(english, "build", boom)
    rc, lines = run(capsys, "prepare", "--rom", str(tmp_path / "g.3ds"), "--data", str(tmp_path / "d"), "--english")
    assert rc == 1
    assert "a.dat string 3" in lines[-1]
    assert not (tmp_path / "d" / build.PREPARED).exists()


def test_prepare_patch_options_are_gone(tmp_path, ok_dump, capsys):
    with pytest.raises(SystemExit):
        build.main(["prepare", "--rom", "g.3ds", "--data", str(tmp_path), "--patch-from", "x"])
    with pytest.raises(SystemExit):
        build.main(["patch", "--data", str(tmp_path), "--download"])
