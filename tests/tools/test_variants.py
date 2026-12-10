import hashlib

import pytest

from fabstyle_tools import variants


def test_variant_en_matches_hash(assets_path, mods_path):
    en = variants.build_variant("en", assets_path, mods_path)
    assert hashlib.sha256(en).hexdigest() == variants.EN_SHA256


def test_variant_jp_is_base(assets_path, mods_path):
    jp = variants.build_variant("jp", assets_path, mods_path)
    assert hashlib.sha256(jp).hexdigest() == variants.CODE_SHA256


def test_variant_en_rejects_wrong_base(assets_path, mods_path, tmp_path):
    en = variants.build_variant("en", assets_path, mods_path)
    (tmp_path / "exefs").mkdir()
    (tmp_path / "exefs" / "code.bin").write_bytes(en)
    with pytest.raises(ValueError, match="expected 584ff537"):
        variants.build_variant("en", tmp_path, mods_path)


def test_variant_en_rejects_wrong_ips(assets_path, tmp_path):
    ips_dir = tmp_path / "0004000000071D00" / "exefs"
    ips_dir.mkdir(parents=True)
    (ips_dir / "code.ips").write_bytes(b"PATCHEOF")
    with pytest.raises(ValueError, match="expected b5802567"):
        variants.build_variant("en", assets_path, tmp_path)


def test_variant_unknown_name(assets_path, mods_path):
    with pytest.raises(ValueError):
        variants.build_variant("fr", assets_path, mods_path)
