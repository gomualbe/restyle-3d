"""GameData/dictionarystrdata.bin: the glossary the phone shows, one entry per term.

Entries are STRIDE bytes apart from the start. Each holds a Shift-JIS string ("TERM\\nexplanation",
lines split by \\n), a 0 byte, 0xFD filling and two 0 bytes at the end.
"""
import hashlib

PATH = "/GameData/dictionarystrdata.bin"
STRIDE = 200
ROOM = STRIDE - 2  # the last two bytes stay 0
FILL = 0xFD
MAX_LINES = 7
MAX_COLS = 33


class DictionaryError(ValueError):
    """An entry is not the one its translation was made for, or the English does not fit."""


def entry_text(raw: bytes, i: int) -> bytes:
    """The string bytes of entry i, without its 0 byte."""
    if not 0 <= i < len(raw) // STRIDE:
        raise DictionaryError(f"entry {i} is past the end of the file")
    field = raw[i * STRIDE:i * STRIDE + ROOM]
    end = field.find(b"\0")
    return field if end < 0 else field[:end]


def src_hash(text: bytes) -> str:
    """First 8 hex chars of the sha1 of an entry's string bytes."""
    return hashlib.sha1(text).hexdigest()[:8]


def apply(raw: bytes, entries: list[dict]) -> bytes:
    """raw with each {"i", "src", "en"} entry written in; DictionaryError when one does not fit."""
    out = bytearray(raw)
    for e in entries:
        i = e["i"]
        if src_hash(entry_text(raw, i)) != e["src"]:
            raise DictionaryError(f"entry {i} differs from the text it was translated from")
        en = e["en"]
        if not en.isascii():
            raise DictionaryError(f"entry {i} is not plain ASCII")
        lines = en.split("\n")
        if len(lines) > MAX_LINES or any(len(line) > MAX_COLS for line in lines):
            raise DictionaryError(f"entry {i} is over {MAX_LINES} lines of {MAX_COLS} characters")
        data = en.encode("ascii") + b"\0"
        if len(data) > ROOM:
            raise DictionaryError(f"entry {i} is over {ROOM - 1} bytes")
        out[i * STRIDE:i * STRIDE + ROOM] = data + bytes([FILL]) * (ROOM - len(data))
    return bytes(out)


INDEX_PATH = "/GameData/dictionarydata.bin"
# The phone's eleven glossary tabs, by the first letter of the English title. Tab n shows the
# entries whose index word has group n; the tab pictures (Dictionary.g1t #1-#11) carry these ranges.
TABS = ("AB", "C", "DE", "F", "GH", "IJKL", "M", "NOP", "QR", "S", "TUVWXYZ")


def sort_key(title: str) -> str:
    """Alphabetical key of a title: case and leading quotes or brackets ignored."""
    return title.lstrip("\"'(").lower()


def tab_of(title: str) -> int:
    first = sort_key(title)[:1].upper()
    for n, letters in enumerate(TABS):
        if first in letters:
            return n
    return len(TABS) - 1


def order(index: bytes, entries: list[dict]) -> bytes:
    """dictionarydata.bin with the entries in English alphabetical order and grouped by TABS.

    The file is one little-endian word per entry: bit 15 a flag kept with its entry, bits 10-14 the
    tab, bits 0-9 the entry number. Unchanged when some entry has no English.
    """
    words = [int.from_bytes(index[k:k + 2], "little") for k in range(0, len(index), 2)]
    titles = {e["i"]: e["en"].split("\n")[0] for e in entries}
    if any((w & 0x3FF) not in titles for w in words):
        return index
    words.sort(key=lambda w: (sort_key(titles[w & 0x3FF]), w & 0x3FF))
    out = bytearray()
    for w in words:
        out += ((w & 0x8000) | tab_of(titles[w & 0x3FF]) << 10 | (w & 0x3FF)).to_bytes(2, "little")
    return bytes(out)
