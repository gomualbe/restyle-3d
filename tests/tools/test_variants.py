import hashlib

import pytest

from fabstyle_tools import variants


def test_variant_jp_is_base(assets_path):
    jp = variants.build_variant("jp", assets_path, None)
    assert hashlib.sha256(jp).hexdigest() == variants.CODE_SHA256


def test_variant_en_runs_the_japanese_code(assets_path, tmp_path):
    """No code patch: English differs only in the RomFS files under mods/."""
    assert variants.build_variant("en", assets_path, tmp_path) == variants.build_variant("jp", assets_path)


def test_variant_rejects_wrong_base(assets_path, tmp_path):
    base = bytearray(variants.build_variant("jp", assets_path))
    base[0] ^= 1
    (tmp_path / "exefs").mkdir()
    (tmp_path / "exefs" / "code.bin").write_bytes(bytes(base))
    with pytest.raises(ValueError, match="expected 584ff537"):
        variants.build_variant("en", tmp_path)


def test_variant_unknown_name(assets_path):
    with pytest.raises(ValueError):
        variants.build_variant("fr", assets_path, None)
