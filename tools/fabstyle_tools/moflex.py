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
    value = 0
    for i in range(4):
        b = data[p]; p += 1
        if i == 3:
            value = (value << 8) | b; break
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
    blocks = []; pos = 0; size = 0; descs = []; head = b""
    while True:
        if not any(data[pos:]): break
        start = pos
        if data[pos:pos + 2] == SYNC:
            head = data[pos:pos + 14]
            size = int.from_bytes(head[12:14], "big") + 1
            p = pos + 14; descs = []
            while True:
                t, p = read_varint(data, p)
                s, p = read_varint(data, p)
                if t == 0:
                    p += s; break
                descs.append((t, data[p:p + s])); p += s
            hdr = data[start:p]
        else:
            p = pos; hdr = b""
        end = start + size
        flags = data[p:p + 1]
        if flags and (flags[0] & 2):
            flags = data[p:p + 3]
        p += len(flags)
        packets = []
        while p < end and data[p] != 0:
            br = BitReader(data, p)
            L1 = br.pop_length(); idx = br.bits(L1); eof = br.bits(1); extra = None
            if eof:
                La = br.pop_length(); a = br.bits(La); one = br.bits(1)
                Lb = br.pop_length(); b = br.bits(Lb * 2 + 26)
                extra = (La, a, one, Lb, b)
            n = br.bits(13) + 1; q = br.aligned()
            packets.append(Packet(idx, eof, extra, data[q:q + n])); p = q + n
        if p < end: p += 1  # the zero byte ending the packet list
        nxt = p if (flags[0] & 1) else end
        blk = Block(start, hdr, descs if hdr else [], flags, nxt - start, packets)
        blocks.append(blk); pos = nxt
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

def repack(data, drop=None):
    if drop is None:
        drop = 1 << 30  # no stream dropped
    items = []
    for blk in parse(data):
        if blk.head:
            items.append(("H", blk))
        for p in blk.packets:
            if p.idx == drop: continue
            idx = p.idx - 1 if p.idx > drop else p.idx
            items.append(("P", blk.flags, Packet(idx, p.eof, p.extra, p.payload)))
    out = bytearray(); start = None; pending_header = b""; pending_flag = b""
    def header_bytes(blk):
        h = blk.head[:12] + (SUB - 1).to_bytes(2, "big")
        for t, pl in blk.descs:
            if pl[0] == drop: continue
            if pl[0] > drop: pl = bytes([pl[0] - 1]) + pl[1:]
            h += bytes([t, len(pl)]) + pl
        return h + b"\x00\x00"
    def open_sub(flags, header=b""):  # hand fix: keep the 2 extra bytes when flags bit1 is set
        nonlocal start
        start = len(out); out.extend(header); out.append(flags[0] | 1); out.extend(flags[1:])
    def close_sub():
        nonlocal start
        if len(out) < start + SUB: out.append(0)
        start = None
    for it in items:
        if it[0] == "H":
            if start is not None: close_sub()
            if pending_header:  # hand fix: a header block with no kept packets still gets its own sub-block
                open_sub(pending_flag, pending_header); close_sub()
            pending_header = header_bytes(it[1]); pending_flag = it[1].flags; continue
        _, f, q = it
        rest = q.payload
        while True:
            if start is None:
                open_sub(f, pending_header or b""); pending_header = b""
            room = start + SUB - len(out)
            full = enc_packet(Packet(q.idx, q.eof, q.extra, rest), q.idx)
            if len(full) <= room:
                out.extend(full)
                if len(out) == start + SUB: start = None
                break
            hdr_len = len(enc_packet(Packet(q.idx, 0, None, b"x"), q.idx)) - 1
            n = min(room - hdr_len, len(rest) - 1)  # hand fix: keep >=1 byte for the eof fragment
            if n < 1:
                close_sub(); continue
            out.extend(enc_packet(Packet(q.idx, 0, None, rest[:n]), q.idx))
            rest = rest[n:]; close_sub()  # hand fix: terminate a short sub-block with its zero byte
    if start is not None: close_sub()
    out.extend(bytes(64))
    return bytes(out)

def frames(data):
    streams = {}
    for blk in parse(data):
        for p in blk.packets:
            st = streams.setdefault(p.idx, {"frames": [], "buf": bytearray()})
            st["buf"].extend(p.payload)
            if p.eof:
                st["frames"].append((p.extra, bytes(st["buf"]))); st["buf"] = bytearray()
    return {k: v["frames"] for k, v in streams.items()}


def data_stream(blocks) -> int | None:
    """Return payload[0] of the first type 4 descriptor found, else None."""
    for blk in blocks:
        for dtype, payload in blk.descs:
            if dtype == 4 and payload:
                return payload[0]
    return None


def needs_fix(data: bytes) -> bool:
    """True if any block lacks the stream flag or a data-stream descriptor exists."""
    blocks = parse(data)
    for blk in blocks:
        if not (blk.flags[:1] and blk.flags[0] & 1):
            return True
    return data_stream(blocks) is not None


def fix_bytes(data: bytes) -> bytes:
    """Drop the embedded stream descriptor and verify frames still match."""
    if not needs_fix(data):
        return data

    drop = data_stream(parse(data))
    new = repack(data, drop)

    fin = frames(data)
    expected = {
        (s - 1 if drop is not None and s > drop else s): f
        for s, f in fin.items()
        if s != drop
    }

    if frames(new) != expected or needs_fix(new):
        raise ParseError("repacked movie does not match the original frames")
    return new


def fix_file(path: Path) -> bool:
    """Rewrite path with fixed bytes; True if it changed."""
    data = path.read_bytes()
    new = fix_bytes(data)
    if new == data:
        return False

    tmp = path.with_name(path.name + ".tmp")
    tmp.write_bytes(new)
    os.replace(tmp, path)
    return True


def fix_movies(romfs: Path) -> int:
    """Fix every *.moflex under romfs/Movie; return the number changed."""
    movie = romfs / "Movie"
    if not movie.is_dir():
        return 0

    return sum(1 for p in sorted(movie.glob("*.moflex")) if fix_file(p))
