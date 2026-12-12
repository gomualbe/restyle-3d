import re
import shutil
import subprocess
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
BUILD = REPO / "build" / "win-clang"
ASSETS = REPO / "original_assets"
M2_LINE = re.compile(
    r"^M2: frame loop reached \(120 vblank waits\) thread=\d+ pc=0x[0-9A-F]{8}$",
    re.MULTILINE,
)


def _run(exe, extra_args, tmp_cwd=REPO):
    return subprocess.run(
        [
            str(exe),
            "--headless",
            "--strict",
            "--frames",
            "120",
            "--assets",
            "original_assets",
            *extra_args,
        ],
        capture_output=True,
        text=True,
        timeout=300,
        cwd=str(REPO),
    )


def _assert_frame_loop(proc):
    combined = (proc.stdout or "") + (proc.stderr or "")
    assert proc.returncode == 0, combined[-2000:]
    assert M2_LINE.search(proc.stdout), combined[-2000:]
    assert "GUEST FAULT" not in combined, combined[-2000:]


def test_boot_jp_reaches_frame_loop():
    exe = BUILD / "FabStyleGame_jp.exe"
    if not exe.exists():
        pytest.skip(f"missing build artifact: {exe}")
    if not (ASSETS / "exheader.json").exists():
        pytest.skip(f"missing assets: {ASSETS / 'exheader.json'}")

    proc = _run(exe, [])
    _assert_frame_loop(proc)


def test_boot_en_reaches_frame_loop(tmp_path, romfs_cache_root):
    exe = BUILD / "FabStyleGame_en.exe"
    if not exe.exists():
        pytest.skip(f"missing build artifact: {exe}")
    if not (ASSETS / "exheader.json").exists():
        pytest.skip(f"missing assets: {ASSETS / 'exheader.json'}")

    patch = REPO / "mods" / "0004000000071D00" / "romfs"
    if not patch.is_dir():
        pytest.skip(f"missing mod patch dir: {patch}")

    data = tmp_path / "data"
    (data / "mods" / "0004000000071D00").mkdir(parents=True, exist_ok=True)
    link = data / "mods" / "0004000000071D00" / "romfs"

    mklink = subprocess.run(
        ["cmd", "/c", "mklink", "/J", str(link), str(patch)],
        capture_output=True,
    )
    if mklink.returncode != 0:
        shutil.copytree(patch, link)

    proc = _run(exe, ["--data", str(data), "--cache", str(romfs_cache_root / "overlay")])
    _assert_frame_loop(proc)
