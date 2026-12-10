"""RomFS (IVFC level 3) directory walker."""
import struct
from typing import BinaryIO, Iterator

NONE = 0xFFFFFFFF


def _align(x: int, a: int) -> int:
    return (x + a - 1) & ~(a - 1)


def iter_files(f: BinaryIO, romfs_offset: int) -> Iterator[tuple]:
    f.seek(romfs_offset)
    ivfc = f.read(0x60)
    if len(ivfc) < 0x60 or ivfc[:4] != b"IVFC":
        raise ValueError("bad RomFS: missing IVFC header")
    master = struct.unpack_from("<I", ivfc, 0x08)[0]
    block = 1 << struct.unpack_from("<I", ivfc, 0x4C)[0]
    l3 = romfs_offset + _align(0x60 + master, block)
    f.seek(l3)
    h = struct.unpack("<10I", f.read(0x28))
    dir_off, dir_size, file_off, file_size, data_off = h[3], h[4], h[7], h[8], h[9]
    f.seek(l3 + dir_off)
    dirs = f.read(dir_size)
    f.seek(l3 + file_off)
    files = f.read(file_size)

    def name_at(buf, pos, n):
        return buf[pos:pos + n].decode("utf-16-le")

    stack = [(0, "")]
    seen = set()
    while stack:
        d, prefix = stack.pop()
        if d in seen:
            raise ValueError("bad RomFS: directory cycle")
        seen.add(d)
        _parent, _sib, child, first_file, _nh, _nl = struct.unpack_from("<6I", dirs, d)
        # files of this directory
        fo = first_file
        while fo != NONE:
            _p, sib, doff, size, _nh, nl = struct.unpack_from("<2IQQ2I", files, fo)
            yield (prefix + "/" + name_at(files, fo + 32, nl), l3 + data_off + doff, size)
            fo = sib
        # subdirectories, first child visited first
        subs = []
        co = child
        while co != NONE:
            _p, sib, _c, _f, _nh, nl = struct.unpack_from("<6I", dirs, co)
            subs.append((co, prefix + "/" + name_at(dirs, co + 24, nl)))
            co = sib
        stack.extend(reversed(subs))
