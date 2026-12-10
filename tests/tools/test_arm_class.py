"""The recompiler's helper_for and the C decode arm_class_of must agree on every word.

Random words (fixed seed, >= 200k) plus every word of the jp code image when assets exist.
Needs build/win-clang/fabstyle_armtest.dll (exports at_class_of).
"""
import ctypes
import random
from pathlib import Path

import pytest

from fabstyle_tools.recomp.emit import helper_for

REPO = Path(__file__).resolve().parents[2]
DLL = REPO / "build" / "win-clang" / "fabstyle_armtest.dll"
SEED = 0xC1A55
RANDOM_WORDS = 200_000

# ArmInsnClass order in include/fabstyle/arm_exec.h
CLASS_OF_HELPER = {
    "UNIMPL": 0, "excl": 1, None: 2, "dataproc": 3, "multiply": 4, "misc": 5,
    "media": 6, "ldst": 7, "ldstm": 8, "vfp": 9, "cp15": 10,
}


@pytest.fixture(scope="module")
def at_class_of():
    if not DLL.exists():
        pytest.skip("build/win-clang/fabstyle_armtest.dll not built")
    lib = ctypes.CDLL(str(DLL))
    lib.at_class_of.argtypes = [ctypes.c_uint32]
    lib.at_class_of.restype = ctypes.c_int
    return lib.at_class_of


def _words(assets_path):
    rnd = random.Random(SEED)
    yield from (rnd.getrandbits(32) for _ in range(RANDOM_WORDS))
    if assets_path is not None:
        code = (assets_path / "exefs" / "code.bin").read_bytes()
        yield from (int.from_bytes(code[i:i + 4], "little") for i in range(0, len(code) - 3, 4))


def test_helper_for_matches_c_class_of(at_class_of, request):
    try:
        assets_path = request.getfixturevalue("assets_path")
    except pytest.skip.Exception:
        assets_path = None
    checked = 0
    for word in _words(assets_path):
        want = CLASS_OF_HELPER[helper_for(word)]
        got = at_class_of(word)
        assert got == want, f"word 0x{word:08X}: arm_class_of={got}, helper_for={want}"
        checked += 1
    assert checked >= RANDOM_WORDS
