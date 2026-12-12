"""MOFLEX movie fix for the English patch.

The patch re-encodes the game's .moflex movies into fixed 4096-byte blocks with
an extra seek-index data stream. The game's 2011 player never sees such a movie
end and stops drawing (the post-cutscene freeze). This module repacks a movie
into the original layout (sequential sub-blocks, flags bit 0 set) and drops the
data stream; every video and audio frame is kept byte for byte.

Code written by the local model (qwen4-35b-a3b), with hand fixes noted inline.
"""
from __future__ import annotations

import os
from dataclasses import dataclass, field
from pathlib import Path

SYNC = b"\x4c\x32"


class ParseError(Exception):
    pass

class BitReader:
    __slots__ = ("data", "byte", "nbit")
    def __init__(self, data, pos):
        self.data = data; self.byte = pos; self.nbit = 0
    def bit(self):
        if self.byte >= len(self.data):
            raise ParseError(f"out of data at byte {self.byte:#x}")
        v = (self.data[self.byte] >> (7 - self.nbit)) & 1
        self.nbit += 1
        if self.nbit == 8:
            self.nbit = 0; self.byte += 1
        return v
    def bits(self, n):
        value = 0
        for _ in range(n):
            value = (value << 1) | self.bit()
        return value
    def pop_length(self):
        n = 1
        while self.bit() == 0:
            n += 1
        return n
    def aligned(self):
        return self.byte + (1 if self.nbit else 0)

def read_varint(data, p):
    """Read a variable-length integer from data at offset p."""
    value = 0
    for i in range(4):
        if p >= len(data):
            raise ParseError(f"truncated varint at {p:#x}")
        b = data[p]
        p += 1
        if i == 3:
            value = (value << 8) | b
            break
        value = (value << 7) | (b & 0x7F)
        if not b & 0x80:
            break
    return value, p

@dataclass
class Packet:
    idx: int
    eof: int
    extra: tuple | None
    payload: bytes

@dataclass
class Block:
    offset: int
    head: bytes
    descs: list = field(default_factory=list)
    flags: bytes = b""
    size: int = 0
    packets: list = field(default_factory=list)

def parse(data):
    """Parse a movie file into its blocks and packets."""
    limit = len(data.rstrip(b"\0"))
    blocks = []
    pos = 0
    size = 0
    descs = []
    head = b""
    while pos < limit:
        start = pos
        if data[pos:pos + 2] == SYNC:
            head = data[pos:pos + 14]
            size = int.from_bytes(head[12:14], "big") + 1
            p = pos + 14
            descs = []
            while True:
                t, p = read_varint(data, p)
                s, p = read_varint(data, p)
                if t == 0:
                    p += s
                    break
                if p + s > len(data):
                    raise ParseError(f"truncated descriptor at {p:#x}")
                descs.append((t, data[p:p + s]))
                p += s
            hdr = data[start:p]
        else:
            if size == 0:
                raise ParseError(f"no movie header at {pos:#x}")
            p = pos
            hdr = b""
        end = start + size
        flags = data[p:p + 1]
        if not flags:
            raise ParseError(f"missing block flags at {p:#x}")
        if flags[0] & 2:
            flags = data[p:p + 3]
        p += len(flags)
        packets = []
        while p < end and data[p] != 0:
            br = BitReader(data, p)
            L1 = br.pop_length()
            idx = br.bits(L1)
            eof = br.bits(1)
            extra = None
            if eof:
                La = br.pop_length()
                a = br.bits(La)
                one = br.bits(1)
                Lb = br.pop_length()
                b = br.bits(Lb * 2 + 26)
                extra = (La, a, one, Lb, b)
            n = br.bits(13) + 1
            q = br.aligned()
            if q + n > end or q + n > len(data):
                raise ParseError(f"packet at {p:#x} runs past its block")
            packets.append(Packet(idx, eof, extra, data[q:q + n]))
            p = q + n
        if p < end:
            p += 1
        nxt = p if (flags[0] & 1) else end
        if nxt <= pos:
            raise ParseError(f"block at {pos:#x} does not advance")
        blk = Block(start, hdr, descs if hdr else [], flags, nxt - start, packets)
        blocks.append(blk)
        pos = nxt
    return blocks


class BitWriter:
    def __init__(self):
        self.bits = []
    def put(self, value, n):
        if n <= 0: return
        value = int(value)
        if value < 0 or (value >> n):
            raise ValueError(f"value {value:#x} does not fit in {n} bits")
        for i in range(n - 1, -1, -1):
            self.bits.append((value >> i) & 1)
    def put_length(self, n):
        if n < 1: raise ValueError("length must be >= 1")
        self.bits.extend([0] * (n - 1)); self.bits.append(1)
    def tobytes(self):
        bits = self.bits + [0] * ((-len(self.bits)) % 8)
        out = bytearray()
        for i in range(0, len(bits), 8):
            byte = 0
            for bit in bits[i:i + 8]:
                byte = (byte << 1) | bit
            out.append(byte)
        return bytes(out)

def enc_packet(p, idx):
    w = BitWriter()
    L1 = max(1, idx.bit_length())
    w.put_length(L1); w.put(idx, L1); w.put(int(bool(p.eof)), 1)
    if p.eof:
        La, a, one, Lb, b = p.extra
        w.put_length(La); w.put(a, La); w.put(one, 1); w.put_length(Lb); w.put(b, Lb * 2 + 26)
    w.put(len(p.payload) - 1, 13)
    return w.tobytes() + bytes(p.payload)


SUB = 4096


STREAM_DESC_TYPES = (1, 2, 3, 4)  # video (1, 3), audio (2), data (4): payload[0] is the stream index


def enc_varint(v: int) -> bytes:
    """Encode a non-negative integer as the varint read_varint decodes."""
    if v < 0 or v >= 1 << 29:
        raise ValueError("varint out of range")
    if v < 1 << 21:
        groups = [v & 0x7F]  # hand fix: qwen's loop dropped the low bits
        v >>= 7
        while v:
            groups.insert(0, v & 0x7F)
            v >>= 7
        return bytes([g | 0x80 for g in groups[:-1]] + [groups[-1]])
    n = v >> 8
    return bytes([0x80 | (n >> 14) & 0x7F, 0x80 | (n >> 7) & 0x7F, 0x80 | n & 0x7F, v & 0xFF])


def renumber(idx: int, drop) -> int:
    """Shift a stream index down by one when it follows the dropped stream."""
    return idx - 1 if drop is not None and idx > drop else idx


def kept_descs(descs, drop):
    """Return descriptors with dropped-stream entries removed and indices renumbered."""
    out = []
    for t, pl in descs:
        if t in STREAM_DESC_TYPES and pl:
            if drop is not None and pl[0] == drop:
                continue
            out.append((t, bytes([renumber(pl[0], drop)]) + pl[1:]))
        else:
            out.append((t, pl))
    return out


def repack_blocks(blocks, drop) -> bytes:
    """Repack blocks into sequential sub-blocks of at most SUB bytes, dropping one stream."""
    items = []
    for blk in blocks:
        if blk.head:
            items.append(("H", blk))
        for p in blk.packets:
            if drop is not None and p.idx == drop:
                continue
            items.append(("P", blk.flags, Packet(renumber(p.idx, drop), p.eof, p.extra, p.payload)))

    def header_bytes(blk):
        descs = b"".join(enc_varint(t) + enc_varint(len(pl)) + pl for t, pl in kept_descs(blk.descs, drop))
        return blk.head[:12] + (SUB - 1).to_bytes(2, "big") + descs + b"\x00\x00"

    out = bytearray()
    start = None
    pending_header = b""
    pending_flag = b""

    def open_sub(flags, header=b""):
        nonlocal start
        start = len(out)
        out.extend(header)  # hand fix: `out +=` would rebind out inside the closure
        out.append(flags[0] | 1)
        out.extend(flags[1:])

    def close_sub():
        nonlocal start
        if len(out) < start + SUB:
            out.append(0)
        start = None  # hand fix: qwen indented this under the if

    for it in items:
        if it[0] == "H":
            if start is not None:
                close_sub()
            if pending_header:
                open_sub(pending_flag, pending_header)
                close_sub()
            pending_header = header_bytes(it[1])
            pending_flag = it[1].flags
            continue
        _, f, q = it
        rest = q.payload
        while True:
            if start is None:
                open_sub(f, pending_header)
                pending_header = b""
            room = start + SUB - len(out)
            full = enc_packet(Packet(q.idx, q.eof, q.extra, rest), q.idx)
            if len(full) <= room:
                out += full
                if len(out) == start + SUB:
                    start = None
                break
            hdr_len = len(enc_packet(Packet(q.idx, 0, None, b"x"), q.idx)) - 1
            n = min(room - hdr_len, len(rest) - 1)
            if n < 1:
                close_sub()
                continue
            out += enc_packet(Packet(q.idx, 0, None, rest[:n]), q.idx)
            rest = rest[n:]
            close_sub()

    if start is not None:
        close_sub()
    if pending_header:
        open_sub(pending_flag, pending_header)
        close_sub()
    out += bytes(64)
    return bytes(out)


def frames(blocks):
    """Reassemble per-stream frame lists of (extra, payload) tuples."""
    out = {}
    buf = {}
    for b in blocks:
        for p in b.packets:
            if p.idx not in buf:
                buf[p.idx] = bytearray()
            buf[p.idx] += p.payload
            if p.eof:
                out.setdefault(p.idx, []).append((p.extra, bytes(buf[p.idx])))
                buf[p.idx] = bytearray()
    return out


def data_stream(blocks):
    """Return the stream index of the first type-4 (data) descriptor, else None."""
    for b in blocks:
        for t, pl in b.descs:
            if t == 4 and pl:
                return pl[0]
    return None


def _needs_fix(blocks) -> bool:
    """True when a block is not sequential or a data stream is present."""
    return any(not b.flags[0] & 1 for b in blocks) or data_stream(blocks) is not None


def repack(data: bytes, drop=None) -> bytes:
    """Repack raw movie data, optionally dropping one stream."""
    return repack_blocks(parse(data), drop)


def needs_fix(data: bytes) -> bool:
    """Return True if the raw movie data requires a fix."""
    return _needs_fix(parse(data))


def fix_bytes(data: bytes) -> bytes:
    """Repack and verify raw movie data, returning it unchanged if no fix is needed."""
    blocks = parse(data)
    if not _needs_fix(blocks):
        return data
    drop = data_stream(blocks)
    new = repack_blocks(blocks, drop)
    out = parse(new)
    expected = {renumber(s, drop): f for s, f in frames(blocks).items() if s != drop}
    if frames(out) != expected:
        raise ParseError("repacked movie does not match the original frames")
    if _needs_fix(out):
        raise ParseError("repacked movie still needs a fix")
    if any(b.size > SUB for b in out):
        raise ParseError("repacked sub-block larger than 4096 bytes")
    if [b.descs for b in out if b.head] != [kept_descs(b.descs, drop) for b in blocks if b.head]:
        raise ParseError("repacked movie headers differ")
    return new


def fix_file(path: Path) -> bool:
    """Fix a single .moflex file in place and report whether it changed."""
    data = path.read_bytes()
    new = fix_bytes(data)
    if new == data:
        return False
    tmp = path.with_name(path.name + ".tmp")
    try:
        tmp.write_bytes(new)
        os.replace(tmp, path)
    except BaseException:
        tmp.unlink(missing_ok=True)
        raise
    return True


def fix_movies(romfs: Path, on_progress=None) -> int:
    """Fix every .moflex file under romfs/Movie and return the number changed."""
    movie = romfs / "Movie"
    if not movie.is_dir():
        return 0
    paths = sorted(movie.glob("*.moflex"))
    changed = 0
    for i, p in enumerate(paths):
        if on_progress is not None:
            on_progress(i, len(paths), p.name)
        if fix_file(p):
            changed += 1
    if on_progress is not None and paths:
        on_progress(len(paths), len(paths), "")
    return changed
