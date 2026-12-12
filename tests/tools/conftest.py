import shutil
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]


@pytest.fixture(scope="session")
def rom_path():
    p = REPO / "FabStyle (Japan).3ds"
    if not p.exists():
        pytest.skip("FabStyle (Japan).3ds not present in repo root")
    return p


@pytest.fixture(scope="session")
def assets_path():
    p = REPO / "original_assets"
    if not (p / "exefs" / "code.bin").exists():
        pytest.skip("original_assets/exefs/code.bin not present")
    return p


@pytest.fixture(scope="session")
def mods_path():
    p = REPO / "mods"
    if not (p / "0004000000071D00" / "exefs" / "code.ips").exists():
        pytest.skip("mods/0004000000071D00/exefs/code.ips not present")
    return p


@pytest.fixture(scope="session")
def romfs_cache_root(tmp_path_factory):
    """One RomFS image cache directory shared by the real-ROM exe tests (deleted at session end)."""
    root = tmp_path_factory.mktemp("romfs_cache")
    yield root
    shutil.rmtree(root, ignore_errors=True)
