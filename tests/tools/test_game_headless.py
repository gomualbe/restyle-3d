"""Game executable regression: a non-ASCII data dir must boot (R9a)."""
import re
import subprocess
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]


def test_headless_nonascii_data_dir(tmp_path, romfs_cache_root):
    import shutil

    exe = REPO / "build" / "win-mingw" / "FabStyleGame_jp.exe"
    src = REPO / "original_assets"
    if not exe.exists() or not (src / "exheader.json").exists() or not (src / "exefs" / "code.bin").exists():
        pytest.skip("jp build or original_assets missing")

    data = tmp_path / "Niccolò 日本 test"
    dst_json = data / "assets" / "exheader.json"
    dst_bin = data / "assets" / "exefs" / "code.bin"
    dst_json.parent.mkdir(parents=True, exist_ok=True)
    dst_bin.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(src / "exheader.json", dst_json)
    shutil.copyfile(src / "exefs" / "code.bin", dst_bin)

    link = data / "assets" / "romfs"
    target = src / "romfs"
    mklink = subprocess.run(
        ["cmd", "/c", "mklink", "/J", str(link), str(target)],
        capture_output=True,
    )
    if mklink.returncode != 0:
        shutil.copytree(target, link)

    result = subprocess.run(
        [str(exe), "--headless", "--strict", "--frames", "120", "--data", str(data), "--cache", str(romfs_cache_root / "plain")],
        capture_output=True,
        timeout=300,
        env={"PATH": r"C:\WINDOWS\system32;C:\WINDOWS", "SYSTEMROOT": r"C:\WINDOWS"},
    )

    stdout = result.stdout.decode("utf-8", errors="replace")
    stderr = result.stderr.decode("utf-8", errors="replace")

    assert result.returncode == 0, stderr
    assert re.search(
        r"^M2: frame loop reached \(120 vblank waits\) thread=\d+ pc=0x[0-9A-F]{8}\r?$",
        stdout,
        re.M,
    )
    assert "cannot read" not in stderr

    # the exe reads the variant from config.ini (default en): whichever image it built is in the shared cache
    assert not list((data / "cache").glob("romfs_*.bin"))
    assert list((romfs_cache_root / "plain").glob("romfs_*.bin"))


def test_headless_frames_reports_m2_line():
    exe = REPO / "build" / "win-mingw" / "FabStyleGame_en.exe"
    src = REPO / "original_assets"
    if not exe.exists():
        pytest.skip(f"missing game executable: {exe}")
    if not (src / "exheader.json").exists():
        pytest.skip(f"missing original asset exheader.json under: {src}")
    if not (src / "exefs" / "code.bin").exists():
        pytest.skip(f"missing original asset exefs/code.bin under: {src}")

    result = subprocess.run(
        [str(exe), "--headless", "--assets", str(src), "--frames", "120"],
        capture_output=True,
        timeout=300,
    )
    stdout = result.stdout.decode("utf-8", errors="replace")

    assert result.returncode == 0, f"game exited with {result.returncode}\n{stdout}"
    pattern = r"^M2: frame loop reached \(120 vblank waits\) thread=\d+ pc=0x[0-9A-F]{8}\r?$"
    assert re.search(pattern, stdout, re.M), f"no M2 line in output:\n{stdout}"


def test_wrong_code_image_is_rejected_with_exit_6(tmp_path):
    """A tampered code.bin must be rejected by the sha256 check (exit 6)."""
    exe = REPO / "build" / "win-mingw" / "FabStyleGame_jp.exe"
    src = REPO / "original_assets"

    if not exe.exists():
        pytest.skip(f"missing executable: {exe}")
    if not (src / "exheader.json").exists():
        pytest.skip(f"missing exheader.json in {src}")
    code_src = src / "exefs" / "code.bin"
    if not code_src.exists():
        pytest.skip(f"missing code.bin in {src / 'exefs'}")

    data = bytearray(code_src.read_bytes())
    assert len(data) > 0x1000, f"code.bin too small to patch: {len(data)} bytes"
    data[0x1000] ^= 1
    bad = tmp_path / "code_bad.bin"
    bad.write_bytes(bytes(data))

    proc = subprocess.run(
        [
            str(exe),
            "--headless",
            "--assets", str(src),
            "--data", str(tmp_path / "data"),
            "--code", str(bad),
        ],
        capture_output=True,
        timeout=60,
        env={
            "PATH": r"C:\WINDOWS\system32;C:\WINDOWS",
            "SYSTEMROOT": r"C:\WINDOWS",
        },
    )

    stderr = proc.stderr.decode("utf-8", errors="replace")
    stdout = proc.stdout.decode("utf-8", errors="replace")

    assert proc.returncode == 6, (
        f"expected exit code 6 for bad code image, got {proc.returncode}\n"
        f"stdout:\n{stdout}\nstderr:\n{stderr}"
    )
    low = stderr.lower()
    assert "does not match" in low, f"'does not match' missing from stderr:\n{stderr}"
    assert "sha256" in low, f"'sha256' missing from stderr:\n{stderr}"
    assert "M2:" not in stdout, (
        f"engine should not have started with a bad code image\nstdout:\n{stdout}"
    )


def test_jp_exe_ignores_config_variant_en(tmp_path, romfs_cache_root):
    exe = REPO / "build" / "win-mingw" / "FabStyleGame_jp.exe"
    src = REPO / "original_assets"

    if not exe.exists():
        pytest.skip(f"missing executable: {exe}")
    if not (src / "exheader.json").exists():
        pytest.skip(f"missing source asset: {src / 'exheader.json'}")
    if not (src / "exefs" / "code.bin").exists():
        pytest.skip(f"missing source asset: {src / 'exefs' / 'code.bin'}")

    data = tmp_path / "data"
    (data / "mods" / "0004000000071D00" / "romfs").mkdir(parents=True, exist_ok=True)
    (data / "config.ini").write_text("[game]\nvariant = en\n", encoding="utf-8")

    cache = romfs_cache_root / "jp_fixed"

    proc = subprocess.run(
        [
            str(exe),
            "--headless",
            "--strict",
            "--frames",
            "120",
            "--assets",
            str(src),
            "--data",
            str(data),
            "--cache",
            str(cache),
        ],
        capture_output=True,
        timeout=300,
        env={
            "PATH": r"C:\WINDOWS\system32;C:\WINDOWS",
            "SYSTEMROOT": r"C:\WINDOWS",
        },
    )

    stdout = proc.stdout.decode("utf-8", errors="replace")
    stderr = proc.stderr.decode("utf-8", errors="replace")

    assert proc.returncode == 0, f"exit code {proc.returncode}\nstderr:\n{stderr}"

    assert re.search(
        r"^M2: frame loop reached \(120 vblank waits\) thread=\d+ pc=0x[0-9A-F]{8}\r?$",
        stdout,
        re.M,
    ), f"frame loop line not found in stdout:\n{stdout}"

    warn_lines = [line.strip() for line in stderr.splitlines()]
    expected = "warning: config.ini variant is en, this executable is jp; using jp"
    assert warn_lines.count(expected) == 1, (
        f"expected exactly one {expected!r} warning line, got "
        f"{warn_lines.count(expected)}\nstderr:\n{stderr}"
    )

    assert (cache / "romfs_jp.bin").exists(), f"missing cache file: {cache / 'romfs_jp.bin'}"
    assert not (cache / "romfs_en.bin").exists(), f"unexpected cache file: {cache / 'romfs_en.bin'}"
