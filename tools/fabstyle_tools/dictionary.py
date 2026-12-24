"""GameData/dictionarystrdata.bin: the glossary the phone shows, one entry per term.

Entries are STRIDE bytes apart from the start. Each holds a Shift-JIS string ("TERM\\nexplanation",
lines split by \\n), a 0 byte, 0xFD filling and two 0 bytes at the end.
"""
import hashlib
import unicodedata

from . import lang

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
        try:
            en = lang.narrow(e["en"])
            en.encode("ascii")
        except ValueError as err:
            raise DictionaryError(f"entry {i} is not plain ASCII: {err}") from err
        lines = en.split("\n")
        if len(lines) > MAX_LINES or any(len(line) > MAX_COLS for line in lines):
            raise DictionaryError(f"entry {i} is over {MAX_LINES} lines of {MAX_COLS} characters")
        data = en.encode("ascii") + b"\0"
        if len(data) > ROOM:
            raise DictionaryError(f"entry {i} is over {ROOM - 1} bytes")
        out[i * STRIDE:i * STRIDE + ROOM] = data + bytes([FILL]) * (ROOM - len(data))
    return bytes(out)


INDEX_PATH = "/GameData/dictionarydata.bin"
# The phone's eleven glossary tabs, by the first letter of the title. Tab n shows the
# entries whose index word has group n; the tab pictures (Dictionary.g1t #1-#11) carry these ranges.
TABS = ("AB", "C", "DE", "F", "GH", "IJKL", "M", "NOP", "QR", "S", "TUVWXYZ")


def sort_key(title: str) -> str:
    """Alphabetical key of a title: case, accents and leading quotes or brackets ignored."""
    plain = unicodedata.normalize("NFD", title).encode("ascii", "ignore").decode("ascii")
    return plain.lstrip("\"'(").lower()


def tab_of(title: str) -> int:
    first = sort_key(title)[:1].upper()
    for n, letters in enumerate(TABS):
        if first in letters:
            return n
    return len(TABS) - 1


def order(index: bytes, entries: list[dict]) -> bytes:
    """dictionarydata.bin with the entries in alphabetical order and grouped by TABS.

    Word i of the file belongs to entry i: bit 15 a flag that is kept, bits 10-14 the tab it is
    listed under, bits 0-9 its place in the whole order. Unchanged when some entry has no text.
    """
    words = [int.from_bytes(index[k:k + 2], "little") for k in range(0, len(index), 2)]
    titles = {e["i"]: e["en"].split("\n")[0] for e in entries}
    if any(i not in titles for i in range(len(words))):
        return index
    ranked = sorted(range(len(words)), key=lambda i: (sort_key(titles[i]), i))
    for place, i in enumerate(ranked):
        words[i] = words[i] & 0x8000 | tab_of(titles[i]) << 10 | place
    return b"".join(w.to_bytes(2, "little") for w in words)
