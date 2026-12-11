"""Game executable regression: a non-ASCII data dir must boot (R9a)."""
import subprocess
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]


@pytest.mark.xfail(reason="M2 in progress: ConnectToPort needs IPC hooks (Task 4)", strict=False)
def test_headless_nonascii_data_dir(tmp_path):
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

    result = subprocess.run(
        [str(exe), "--headless", "--data", str(data)],
        capture_output=True,
        timeout=300,
        env={"PATH": r"C:\WINDOWS\system32;C:\WINDOWS", "SYSTEMROOT": r"C:\WINDOWS"},
    )

    stdout = result.stdout.decode("utf-8", errors="replace")
    stderr = result.stderr.decode("utf-8", errors="replace")

    assert result.returncode == 0, stderr
    assert "SVC 0x21 at 0x00104B30 r0=0FFFFFE8 r1=00000000 r2=00000000 r3=00000000" in stdout
    assert "cannot read" not in stderr


import re  # noqa: E402


@pytest.mark.xfail(reason="M2 needs the boot to pass ndm:u and the later services (Task 9)", strict=False)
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
    pattern = r"^M2: frame loop reached \(120 vblank waits\) thread=\d+ pc=0x[0-9A-F]{8}$"
    assert re.search(pattern, stdout, re.M), f"no M2 line in output:\n{stdout}"
