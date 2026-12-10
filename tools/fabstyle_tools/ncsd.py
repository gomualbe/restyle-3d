"""NCSD/CIA container location, NCCH header, ExHeader and ExeFS parsing."""
import struct
from dataclasses import dataclass
from typing import BinaryIO

MEDIA_UNIT = 0x200


@dataclass
class Ncch:
    offset: int
    product_code: str
    title_id: int
    exheader: bytes
    exefs_offset: int
    romfs_offset: int


def _align64(x: int) -> int:
    return (x + 63) & ~63


def _read_at(f: BinaryIO, off: int, n: int) -> bytes:
    f.seek(off)
    return f.read(n)


def locate_ncch(f: BinaryIO) -> int:
    head = _read_at(f, 0, 0x200)
    if len(head) >= 0x104 and head[0x100:0x104] == b"NCSD":
        off = struct.unpack_from("<I", head, 0x120)[0] * MEDIA_UNIT
    elif len(head) >= 0x14 and struct.unpack_from("<I", head, 0)[0] == 0x2020:
        cert, ticket, tmd = struct.unpack_from("<III", head, 0x08)
        off = _align64(0x2020) + _align64(cert) + _align64(ticket) + _align64(tmd)
    else:
        raise ValueError("unsupported dump format")
    hdr = _read_at(f, off, 0x200)
    if len(hdr) < 0x200 or hdr[0x100:0x104] != b"NCCH":
        raise ValueError("unsupported dump format")
    if not hdr[0x18F] & 0x04:
        raise ValueError("encrypted NCCH not supported")
    return off


def open_ncch(f: BinaryIO) -> Ncch:
    off = locate_ncch(f)
    hdr = _read_at(f, off, 0x200)
    title_id = struct.unpack_from("<Q", hdr, 0x118)[0]
    product = hdr[0x150:0x160].split(b"\0")[0].decode("ascii", "replace")
    exefs = struct.unpack_from("<I", hdr, 0x1A0)[0]
    romfs = struct.unpack_from("<I", hdr, 0x1B0)[0]
    return Ncch(
        offset=off,
        product_code=product,
        title_id=title_id,
        exheader=_read_at(f, off + 0x200, 0x400),
        exefs_offset=off + exefs * MEDIA_UNIT,
        romfs_offset=off + romfs * MEDIA_UNIT,
    )


def parse_exheader(raw: bytes) -> dict:
    def seg(o):
        addr, pages, size = struct.unpack_from("<III", raw, o)
        return {"addr": addr, "pages": pages, "size": size}

    services = []
    for i in range(34):
        s = raw[0x250 + i * 8:0x258 + i * 8].split(b"\0")[0]
        if s:
            services.append(s.decode("ascii", "replace"))
    return {
        "title": raw[0:8].split(b"\0")[0].decode("ascii", "replace"),
        "text": seg(0x10),
        "rodata": seg(0x20),
        "data": seg(0x30),
        "stack_size": struct.unpack_from("<I", raw, 0x1C)[0],
        "bss_size": struct.unpack_from("<I", raw, 0x3C)[0],
        "code_compressed": bool(raw[0xD] & 1),
        "services": services,
    }


def read_exefs(f: BinaryIO, ncch: Ncch) -> dict:
    hdr = _read_at(f, ncch.exefs_offset, 0x200)
    files = {}
    for i in range(10):
        name, off, size = struct.unpack_from("<8sII", hdr, i * 16)
        name = name.split(b"\0")[0].decode("ascii")
        if not name:
            continue
        files[name] = _read_at(f, ncch.exefs_offset + 0x200 + off, size)
    return files
