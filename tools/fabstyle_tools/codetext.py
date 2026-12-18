"""Japanese strings inside the game's program, as an IPS patch Zakuro applies when the game starts.

Zakuro reads mods/TITLE/exefs/code.ips. Each translated string is written where it was, followed
by a 0 and 0 filling. Only string bytes and pointer words in the program's data change, and the
few instructions months.py gives (the month names).

A string the program reaches only through pointer words in its data area (read-only data and
data, where it keeps its string tables) moves: all such strings are packed again into the room
the fields leave, so English longer than its Japanese fits, and every pointer word to a string is
changed. A string the program reaches some other way stays put, and its English must fit.

The linker shares endings: "XYZ" and "YZ" can be one string, with a pointer to its middle. Such
a field lists that pointer under "tails" ({"at": byte, "en": text}). When the field's English ends
with the tail's, the pointer goes to that ending; otherwise the tail's English moves to a string
of its own.
"""
import struct

from . import tables

FILE = "exefs/code.ips"
BASE = 0x100000  # where code.bin is loaded
POINTERS = (0x185000, 0x1C8B04)  # FabStyle's read-only data and data, as offsets in code.bin


def _words(code: bytes, lo: int, hi: int) -> dict[int, list[int]]:
    """Address -> offsets of the aligned words in [lo, hi) holding it."""
    out: dict[int, list[int]] = {}
    lo = (lo + 3) & ~3
    hi = min(hi, len(code)) & ~3
    for i, v in enumerate(struct.unpack_from(f"<{(hi - lo) // 4}I", code, lo) if hi > lo else ()):
        out.setdefault(v, []).append(lo + 4 * i)
    return out


def _ascii(text: str, off: int) -> bytes:
    if not text.isascii():
        raise tables.TableError(f"field {off:#x} is not plain ASCII")
    return text.encode("ascii")


def pack(code: bytes, fields: list[dict], area: tuple[int, int] = POINTERS,
         extra: list[tuple[int, bytes]] = ()) -> bytes:
    """The IPS patch for these fields, and for the bytes of extra ((offset, bytes): changed
    instructions, see months.py); tables.TableError when one does not fit."""
    inside = _words(code, *area)
    outside = {**_words(code, 0, area[0]), **_words(code, area[1], len(code))}
    out = bytearray(code)
    free: list[list[int]] = []  # [start, end) of room nobody points at
    moves: list[tuple[bytes, list[tuple[int, int, str]]]] = []  # text, [(old address, byte in text, name)]
    words: list[int] = []

    def point(addr: int, new: int, name: str) -> None:
        if addr in outside or addr not in inside:
            raise tables.TableError(f"field {name} cannot move: the program reaches it another way")
        for w in inside[addr]:
            out[w:w + 4] = struct.pack("<I", new)
            words.append(w)

    for f in sorted(fields, key=lambda f: f["off"]):
        off, size = f["off"], f["len"]
        tables.apply(code, [{**f, "en": ""}], fill=0)  # same source text as the translation
        tails = {t["at"]: t["en"] for t in f.get("tails", [])}
        for k in range(1, size):
            if (BASE + off + k in inside or BASE + off + k in outside) and k not in tails:
                raise tables.TableError(f"field {off:#x} has a pointer to +{k}: give it a tail")
        data = _ascii(f["en"], off) + b"\0"
        shared = []  # a tail the English ends with points into it, like the linker did
        for k, en in tails.items():
            tail = _ascii(en, off) + b"\0"
            if data.endswith(tail):
                shared.append((BASE + off + k, len(data) - len(tail), f"{off:#x}+{k}"))
            else:
                moves.append((tail, [(BASE + off + k, 0, f"{off:#x}+{k}")]))
        out[off:off + size] = bytes(size)
        movable = BASE + off in inside and BASE + off not in outside
        if len(data) <= size and not movable:
            out[off:off + len(data)] = data
            free.append([off + len(data), off + size])
            for addr, at, name in shared:
                if addr != BASE + off + at:
                    point(addr, BASE + off + at, name)
        else:
            moves.append((data, [(BASE + off, 0, f"{off:#x}")] + shared))
            free.append([off, off + size])

    joined: list[list[int]] = []
    for r in sorted(free):
        if joined and joined[-1][1] == r[0]:
            joined[-1][1] = r[1]
        elif r[1] > r[0]:
            joined.append(r)
    free = sorted(joined, key=lambda r: r[1] - r[0])  # smallest room that fits first

    for data, targets in sorted(moves, key=lambda m: -len(m[0])):
        room = next((r for r in free if r[1] - r[0] >= len(data)), None)
        if room is None:
            raise tables.TableError(f"field {targets[0][2]}: no room for {len(data) - 1} characters")
        out[room[0]:room[0] + len(data)] = data
        for addr, at, name in targets:
            point(addr, BASE + room[0] + at, name)
        room[0] += len(data)

    for off, data in extra:
        out[off:off + len(data)] = data
    parts = [b"PATCH"]
    for off, size in sorted([(f["off"], f["len"]) for f in fields] + [(w, 4) for w in words]
                            + [(off, len(data)) for off, data in extra]):
        if off >= 1 << 24 or off == 0x454F46:  # IPS offsets are 3 bytes; "EOF" would end the patch
            raise tables.TableError(f"field {off:#x} cannot be addressed in an IPS patch")
        parts.append(off.to_bytes(3, "big") + size.to_bytes(2, "big") + out[off:off + size])
    parts.append(b"EOF")
    return b"".join(parts)
