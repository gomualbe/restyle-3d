import re
import subprocess
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
BUILD = REPO / "build" / "win-clang"
ASSETS = REPO / "original_assets"
# Byte-identical M1 halt line (the M1 trap, src/game/svc_trap.cpp, was removed in M2).
M1_LINE = re.compile(
    r"^SVC 0x21 at 0x00104B30 r0=0FFFFFE8 r1=00000000 r2=00000000 r3=00000000$", re.MULTILINE)


@pytest.mark.xfail(reason="M2 in progress, replaced in Task 9", strict=False)
def test_boot_headless_prints_first_svc():
    exe = BUILD / "FabStyleGame_jp.exe"
    if not exe.exists():
        pytest.skip(f"{exe} not built")
    if not (ASSETS / "exheader.json").exists():
        pytest.skip(f"{ASSETS} not extracted")
    proc = subprocess.run([str(exe), "--headless", "--assets", "original_assets"],
                          capture_output=True, text=True, timeout=120, cwd=str(REPO))
    combined = proc.stdout + proc.stderr
    assert proc.returncode == 0, combined[-2000:]
    assert M1_LINE.search(proc.stdout), proc.stdout[-2000:]
    assert "GUEST FAULT" not in combined
    assert "unimplemented" not in combined
