import hashlib
import json
import struct

import pytest

from fabstyle_tools import ncsd, romfs
from fabstyle_tools.extract import extract


def _ncch(product=b"CTR-P-AFVJ", nocrypto=True):
    h = bytearray(0x200)
    h[0x100:0x104] = b"NCCH"
    h[0x150:0x150 + len(product)] = product
    if nocrypto:
        h[0x18F] = 0x04
    return bytes(h)


def _cia(ncch):
    hdr = bytearray(0x2020)
    struct.pack_into("<I", hdr, 0, 0x2020)
    struct.pack_into("<III", hdr, 0x08, 0xA00, 0x350, 0xB34)
    off = 0x2040 + 0xA00 + 0x380 + 0xB40
    return bytes(hdr) + bytes(off - 0x2020) + ncch, off


def test_locate_ncch_cia(tmp_path):
    data, off = _cia(_ncch())
    p = tmp_path / "x.cia"
    p.write_bytes(data)
    with open(p, "rb") as f:
        assert ncsd.locate_ncch(f) == off == 0x2040 + 0xA00 + 0x380 + 0xB40


def test_locate_ncch_rejects_unknown(tmp_path):
    p = tmp_path / "z.bin"
    p.write_bytes(bytes(0x200))
    with open(p, "rb") as f, pytest.raises(ValueError, match="unsupported dump format"):
        ncsd.locate_ncch(f)


def test_locate_ncch_rejects_encrypted(tmp_path):
    data, _ = _cia(_ncch(nocrypto=False))
    p = tmp_path / "e.cia"
    p.write_bytes(data)
    with open(p, "rb") as f, pytest.raises(ValueError, match="encrypted NCCH not supported"):
        ncsd.locate_ncch(f)


def test_extract_rejects_wrong_product_code(tmp_path):
    data, _ = _cia(_ncch(product=b"CTR-P-XXXX"))
    p = tmp_path / "w.cia"
    p.write_bytes(data)
    with pytest.raises(ValueError, match="CTR-P-AFVJ"):
        extract(p, tmp_path / "out")


@pytest.fixture(scope="module")
def rom(rom_path):
    with open(rom_path, "rb") as f:
        ncch = ncsd.open_ncch(f)
        yield f, ncch


def test_extract_code_bin(rom, tmp_path, rom_path):
    f, ncch = rom
    code = ncsd.read_exefs(f, ncch)[".code"]
    from fabstyle_tools import blz
    code = blz.decompress(code)
    assert len(code) == 0x1C9000
    assert hashlib.sha256(code).hexdigest() == \
        "584ff53761d99437638c19dc3dcbff84a4832c0f4211b0e2befdfef5e4348375"


def test_exheader(rom):
    f, ncch = rom
    assert ncch.product_code == "CTR-P-AFVJ"
    h = ncsd.parse_exheader(ncch.exheader)
    assert h["title"] == "FabStyle"
    assert h["text"] == {"addr": 0x100000, "pages": 389, "size": 0x1841FC}
    assert h["rodata"]["addr"] == 0x285000
    assert h["data"]["addr"] == 0x2BA000 and h["data"]["size"] == 0xEB04
    assert h["bss_size"] == 0x2FEE4 and h["stack_size"] == 0x4000
    assert h["code_compressed"] is True
    assert "gsp::Gpu" in h["services"]


def test_romfs_listing(rom):
    f, ncch = rom
    files = {p: (o, s) for p, o, s in romfs.iter_files(f, ncch.romfs_offset)}
    assert len(files) == 3436
    assert "/Msg/msgsec000.dat" in files
    assert "/Movie/3DS_FAB_OP.moflex" in files


def test_extract_rejects_wrong_code_hash(rom_path, tmp_path, monkeypatch):
    from fabstyle_tools import extract as ex
    assert ex.CODE_SHA256.startswith("584ff537")
    monkeypatch.setattr(ex, "CODE_SHA256", "0" * 64)
    out = tmp_path / "out"
    with pytest.raises(ValueError, match="584ff537") as e:
        ex.extract(rom_path, out)
    assert "0" * 64 in str(e.value) or "expected" in str(e.value)
    assert not out.exists()


def test_extract_writes_title_id_to_exheader_json(rom, rom_path, tmp_path):
    from fabstyle_tools.extract import extract

    extract(rom_path, tmp_path / "out")

    data = json.loads((tmp_path / "out" / "exheader.json").read_text(encoding="utf-8"))
    assert data["title_id"] == "0004000000071D00"
