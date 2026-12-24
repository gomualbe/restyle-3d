"""GameData/*.bin tables with fixed text fields (item, brand, shop, colour names and the like).

A field holds a Shift-JIS string, a 0 byte (unless the text fills it) and 0xFD filling. The
translation names each field by its offset and size; the English replaces the text in place.
"""
import hashlib

from . import lang

FILL = 0xFD


class TableError(ValueError):
    """A field is not the one its translation was made for, or the English does not fit."""


def field_text(raw: bytes, off: int, size: int) -> bytes:
    """The string bytes of the field, without its 0 byte."""
    if off < 0 or size < 1 or off + size > len(raw):
        raise TableError(f"field {off:#x} (+{size}) is outside the file")
    field = raw[off:off + size]
    end = field.find(b"\0")
    return field if end < 0 else field[:end]


def src_hash(text: bytes) -> str:
    """First 8 hex chars of the sha1 of a field's string bytes."""
    return hashlib.sha1(text).hexdigest()[:8]


def narrow(text: str, off: int) -> bytes:
    """The bytes of a translated text; TableError when the game's narrow letters cannot show it."""
    try:
        return lang.narrow(text).encode("ascii")
    except ValueError as e:
        raise TableError(f"field {off:#x} is not plain ASCII: {e}") from e


def apply(raw: bytes, fields: list[dict], fill: int = FILL) -> bytes:
    """raw with each {"off", "len", "src", "en"} field written in; TableError when one does not fit."""
    out = bytearray(raw)
    for f in fields:
        off, size = f["off"], f["len"]
        if src_hash(field_text(raw, off, size)) != f["src"]:
            raise TableError(f"field {off:#x} differs from the text it was translated from")
        data = narrow(f["en"], off) + b"\0"
        if len(data) > size:
            raise TableError(f"field {off:#x} is over {size - 1} characters")
        out[off:off + size] = data + bytes([fill]) * (size - len(data))
    return bytes(out)
