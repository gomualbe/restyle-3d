from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]


@pytest.fixture(scope="session")
def rom_path():
    p = REPO / "FabStyle (Japan).3ds"
    if not p.exists():
        pytest.skip("FabStyle (Japan).3ds not present in repo root")
    return p
