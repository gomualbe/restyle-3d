import re
import subprocess
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
BUILD = REPO / "build" / "win-clang"
SVC_LINE = re.compile(r"^SVC 0x[0-9A-F]{2} at 0x00[0-9A-F]{6}", re.MULTILINE)


def _boot(exe_name):
    exe = BUILD / exe_name
    if not exe.exists():
        pytest.skip(f"{exe} not built")
    proc = subprocess.run([str(exe)], capture_output=True, text=True, timeout=120,
                          cwd=str(REPO))
    combined = proc.stdout + proc.stderr
    assert proc.returncode == 0, combined[-2000:]
    assert SVC_LINE.search(proc.stdout), proc.stdout[-2000:]
    assert "GUEST FAULT" not in combined
    assert "unimplemented" not in combined


def test_jp_reaches_first_svc():
    _boot("fabstyle_jp.exe")


def test_en_reaches_first_svc():
    _boot("fabstyle_en.exe")
