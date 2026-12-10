"""Backward LZ (BLZ / "bottom LZ") decompression used for 3DS ExeFS .code."""
import struct


def decompress(data: bytes) -> bytes:
    n = len(data)
    if n < 8:
        raise ValueError("BLZ stream too short")
    word, _inc = struct.unpack_from("<II", data, n - 8)
    buf_top = word & 0xFFFFFF
    hdr_len = word >> 24
    if hdr_len < 8 or buf_top > n or buf_top < hdr_len:
        raise ValueError("bad BLZ footer")
    stop = n - buf_top          # bytes before this are stored raw
    pos = n - hdr_len
    out = bytearray()           # produced back-to-front
    while pos > stop:
        flags = data[pos - 1]
        pos -= 1
        for bit in range(7, -1, -1):
            if pos <= stop:
                break
            if flags & (1 << bit):
                if pos - 2 < stop:
                    raise ValueError("truncated BLZ back-reference")
                v = data[pos - 2] | (data[pos - 1] << 8)
                pos -= 2
                length = (v >> 12) + 3
                disp = (v & 0xFFF) + 3
                if disp > len(out):
                    raise ValueError("BLZ back-reference before start")
                for _ in range(length):
                    out.append(out[-disp])
            else:
                out.append(data[pos - 1])
                pos -= 1
    out.reverse()
    return bytes(data[:stop]) + bytes(out)
