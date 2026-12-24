"""GameData/persondata.bin: each character's name (shown over their lines) and title.

Records are 0xB0 bytes apart from 0x80. A record starts with the name field (13 bytes) and the
title field (33 bytes) follows it. Each field holds a Shift-JIS string, a 0 byte and 0xFD filling.
"""
import hashlib

from . import lang

FIRST = 0x80
STRIDE = 0xB0
NAME_LEN = 13
TITLE_LEN = 33
FILL = 0xFD


class PersonError(ValueError):
    """A field the translation names does not hold the text it was made for."""


def field_len(off: int) -> int:
    """Size of the field at off: a name or a title."""
    rel = (off - FIRST) % STRIDE
    if off < FIRST or rel not in (0, NAME_LEN):
        raise PersonError(f"{off:#x} is not the start of a name or title field")
    return NAME_LEN if rel == 0 else TITLE_LEN


def field_text(raw: bytes, off: int) -> bytes:
    """The string bytes of the field at off, without its 0 byte."""
    field = raw[off:off + field_len(off)]
    end = field.find(b"\0")
    return field if end < 0 else field[:end]


def src_hash(text: bytes) -> str:
    """First 8 hex chars of the sha1 of the field's string."""
    return hashlib.sha1(text).hexdigest()[:8]


def apply(raw: bytes, fields: list[dict]) -> bytes:
    """raw with each {"off", "src", "en"} field replaced; PersonError when one does not fit."""
    out = bytearray(raw)
    for f in fields:
        off = int(f["off"], 16)
        size = field_len(off)
        if off + size > len(raw):
            raise PersonError(f"{f['off']} is past the end of the file")
        if src_hash(field_text(raw, off)) != f["src"]:
            raise PersonError(f"{f['off']} does not hold the text this translation was made for")
        try:
            en = lang.narrow(f["en"]).encode("ascii")
        except ValueError as e:
            raise PersonError(f"{f['off']} is not plain ASCII: {e}") from e
        if len(en) >= size or b"\0" in en:
            raise PersonError(f"{f['off']}: {f['en']!r} is longer than {size - 1} characters")
        out[off:off + size] = en + b"\0" + bytes([FILL]) * (size - len(en) - 1)
    return bytes(out)


RANK = NAME_LEN + TITLE_LEN  # one byte after the title: the record's place in the character list


def rerank(raw: bytes, fields: list[dict]) -> bytes:
    """raw with every record's list place set to English alphabetical order of the names.

    Records whose name has no English keep their old order, after the others.
    """
    count = (len(raw) - FIRST + STRIDE - 1) // STRIDE
    names = {int(f["off"], 16): f["en"] for f in fields}
    starts = [FIRST + k * STRIDE for k in range(count) if FIRST + k * STRIDE + RANK < len(raw)]
    starts.sort(key=lambda s: (s not in names, names.get(s, "").lower(), raw[s + RANK]))
    out = bytearray(raw)
    for place, s in enumerate(starts):
        out[s + RANK] = place
    return bytes(out)
