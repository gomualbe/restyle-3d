"""Tests for the prepare command (written by qwen4-35b-a3b)."""
from pathlib import Path

import pytest

from fabstyle_tools import build, extract, fontpack, patch


def run(capsys, *argv):
    """Run the CLI with argv and return its exit code plus output lines."""
    rc = build.main(list(argv))
    return (rc, capsys.readouterr().out.splitlines())


@pytest.fixture
def ok_dump(monkeypatch):
    """Accept every dump so tests never touch a real ROM."""
    monkeypatch.setattr(extract, "check_dump", lambda rom: None)
    calls = []
    monkeypatch.setattr(fontpack, "install_from_rom", lambda rom, title_dir: calls.append((rom, title_dir)) or [])
    return calls


def test_prepare_japanese_writes_marker_and_removes_mods(tmp_path, ok_dump, capsys):
    """A plain prepare writes the jp marker and drops the title's mods."""
    (tmp_path / "d" / "mods" / build.TITLE).mkdir(parents=True)
    (tmp_path / "d" / "mods" / build.TITLE / "x").write_text("junk", encoding="utf-8")
    rc, _ = run(capsys, "prepare", "--rom", str(tmp_path / "g.3ds"), "--data", str(tmp_path / "d"))
    assert rc == 0
    assert (tmp_path / "d" / build.PREPARED).read_text(encoding="utf-8") == "jp\n"
    assert not (tmp_path / "d" / "mods" / build.TITLE).exists()


def test_prepare_english_calls_run_patch_download(tmp_path, ok_dump, capsys, monkeypatch):
    """--english downloads the patch and records no source path."""
    recorded = {}

    def fake_run_patch(data, *, download, src=None, emit=None):
        recorded["download"] = download
        recorded["src"] = src
        return data / "mods" / build.TITLE

    monkeypatch.setattr(patch, "run_patch", fake_run_patch)
    rc, _ = run(capsys, "prepare", "--rom", str(tmp_path / "g.3ds"), "--data", str(tmp_path / "d"), "--english")
    assert rc == 0
    assert recorded["download"] is True
    assert recorded["src"] is None
    assert (tmp_path / "d" / build.PREPARED).read_text(encoding="utf-8") == "en\n"


def test_prepare_patch_from_passes_source(tmp_path, ok_dump, capsys, monkeypatch):
    """--patch-from hands the local patch file to run_patch."""
    z = tmp_path / "fab.zip"
    z.write_bytes(b"zip")
    recorded = {}

    def fake_run_patch(data, *, download, src=None, emit=None):
        recorded["download"] = download
        recorded["src"] = src
        return data / "mods" / build.TITLE

    monkeypatch.setattr(patch, "run_patch", fake_run_patch)
    rc, _ = run(capsys, "prepare", "--rom", str(tmp_path / "g.3ds"), "--data", str(tmp_path / "d"), "--patch-from", str(z))
    assert rc == 0
    assert recorded["download"] is False
    assert recorded["src"] == z


def test_prepare_bad_dump_wrong_input(tmp_path, monkeypatch, capsys):
    """An encrypted dump exits with code 2 and leaves no marker."""

    def boom(rom):
        raise ValueError("encrypted dump: decrypt it and try again")

    monkeypatch.setattr(extract, "check_dump", boom)
    rc, lines = run(capsys, "prepare", "--rom", str(tmp_path / "g.3ds"), "--data", str(tmp_path / "d"))
    assert rc == 2
    assert lines[-1] == "wrong-input game encrypted dump: decrypt it and try again"
    assert not (tmp_path / "d" / build.PREPARED).exists()


def test_prepare_failed_patch_leaves_no_marker(tmp_path, ok_dump, capsys, monkeypatch):
    """A failing patch clears a stale marker before reporting the error."""

    def boom(data, *, download, src=None, emit=None):
        raise patch.PatchError("boom")

    (tmp_path / "d").mkdir(parents=True)
    (tmp_path / "d" / build.PREPARED).write_text("en\n", encoding="utf-8")
    monkeypatch.setattr(patch, "run_patch", boom)
    rc, _ = run(capsys, "prepare", "--rom", str(tmp_path / "g.3ds"), "--data", str(tmp_path / "d"), "--english")
    assert rc == 1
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


def test_prepare_english_installs_font_pack(tmp_path, ok_dump, capsys, monkeypatch):
    """The English prepare writes the font pack into the title's mods folder."""
    monkeypatch.setattr(patch, "run_patch", lambda data, *, download, src=None, emit=None: None)
    rc, _ = run(capsys, "prepare", "--rom", str(tmp_path / "g.3ds"), "--data", str(tmp_path / "d"), "--english")
    assert rc == 0
    assert ok_dump == [(tmp_path / "g.3ds", tmp_path / "d" / "mods" / build.TITLE)]


def test_prepare_japanese_has_no_font_pack(tmp_path, ok_dump, capsys):
    """The Japanese prepare leaves the font alone."""
    rc, _ = run(capsys, "prepare", "--rom", str(tmp_path / "g.3ds"), "--data", str(tmp_path / "d"))
    assert rc == 0
    assert ok_dump == []


def test_prepare_failed_font_pack_leaves_no_marker(tmp_path, ok_dump, capsys, monkeypatch):
    """A font pack that cannot be written fails the prepare."""
    monkeypatch.setattr(patch, "run_patch", lambda data, *, download, src=None, emit=None: None)

    def boom(rom, title_dir):
        raise ValueError("/UI/font.g1t is not in the dump")

    monkeypatch.setattr(fontpack, "install_from_rom", boom)
    rc, _ = run(capsys, "prepare", "--rom", str(tmp_path / "g.3ds"), "--data", str(tmp_path / "d"), "--english")
    assert rc != 0
    assert not (tmp_path / "d" / build.PREPARED).exists()
