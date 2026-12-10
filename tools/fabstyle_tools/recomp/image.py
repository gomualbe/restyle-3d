"""Helpers for reading the recomp target image (code.bin, VA-indexed)."""
import struct

TEXT_BASE = 0x100000
TEXT_END = 0x285000  # text VA [0x100000, 0x285000); file offset = VA - 0x100000 (rodata starts here)
RODATA_BASE = 0x285000
RODATA_SIZE = 0x3434C
DATA_BASE = 0x2BA000
DATA_SIZE = 0xEB04

RODATA_OFF = 0x185000
DATA_OFF = 0x1BA000


class Image:
    """A flat image of the target binary, indexed by virtual address."""

    segments = [
        ("text", TEXT_BASE, TEXT_END, 0),
        ("rodata", RODATA_BASE, RODATA_BASE + RODATA_SIZE, RODATA_OFF),
        ("data", DATA_BASE, DATA_BASE + DATA_SIZE, DATA_OFF),
    ]

    def __init__(self, code: bytes):
        self.code = bytes(code)

    def in_text(self, addr: int) -> bool:
        """True iff `addr` lies inside the text segment."""
        return TEXT_BASE <= addr < TEXT_END

    def _offset(self, addr: int) -> int:
        for _name, va_start, va_end, file_off in self.segments:
            if va_start <= addr < va_end:
                return file_off + (addr - va_start)
        raise ValueError("address 0x%X is not mapped" % addr)

    def word(self, addr: int) -> int:
        """Return the little-endian 32-bit word stored at VA `addr`."""
        if addr % 4 != 0:
            raise ValueError("unaligned address 0x%X" % addr)
        off = self._offset(addr)
        if off + 4 > len(self.code):
            raise ValueError("word at 0x%X reads past the end of the image" % addr)
        return struct.unpack_from("<I", self.code, off)[0]
