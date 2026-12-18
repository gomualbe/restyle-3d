#!/usr/bin/env python3
"""Dev tool: list the Shift-JIS text fields of the fixed-record tables in GameData/.

A field holds text, a 0 byte and 0xFD filling up to its end. Fields that end at the same place in
every record are found from the ones with filling; a field its text fills completely is then found
by its place too. Writes work/tables/<file>.json: [{"off", "len", "ja"}], for translating.

Usage: python -I scripts/find_text_fields.py [romfs dir]
"""
import json
import sys
from collections import Counter
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
FILES = ["branddata.bin", "categorydata.bin", "cheekcolordata.bin", "designdata.bin",
         "eyebrowshapedata.bin", "eyecolordata.bin", "eyelashtypedata.bin", "eyeshadowdata.bin",
         "haircolordata.bin", "hairstyledata.bin", "itemdata.bin", "lipcolordata.bin", "MailData.bin",
         "shopdata.bin", "skincolordata.bin", "strategydata.bin"]


def _text(raw: bytes, start: int, end: int) -> str | None:
    """The field's text when raw[start:end] is Shift-JIS text, a 0 byte and filling (or text only)."""
    field = raw[start:end]
    cut = field.find(b"\0")
    body, rest = (field, b"") if cut < 0 else (field[:cut], field[cut + 1:])
    if any(b not in (0, 0xFD) for b in rest) or not body:
        return None
    try:
        text = body.decode("shift_jis")
    except UnicodeDecodeError:
        return None
    return text if text.replace("\n", "").replace("\u3000", " ").isprintable() else None


def filled_fields(raw: bytes) -> list[tuple[int, int]]:
    """(start, end) of each field that has filling: its text starts after a byte that is not text."""
    out, i = [], 0
    while True:
        z = raw.find(b"\0\xfd", i)
        if z < 0:
            return out
        end = z + 1
        while end < len(raw) and raw[end] == 0xFD:
            end += 1
        start = z
        while True:  # back over the text, two bytes at a time where a character takes two
            step = next((n for n in (1, 2) if start - n >= i and _text(raw, start - n, end) is not None), 0)
            if not step:
                break
            start -= step
        if start < z:
            out.append((start, end))
        i = end


def fields(raw: bytes) -> list[tuple[int, int]]:
    """Every text field: the filled ones, then the same places in every other record. Fields of one
    length are taken to be one column of the table, repeating every stride bytes."""
    found = filled_fields(raw)
    by_len: dict[int, list[int]] = {}
    for s, e in found:
        by_len.setdefault(e - s, []).append(e)
    taken = set()
    for s, e in found:
        taken.update(range(s, e))
    out = list(found)
    for length, ends in by_len.items():
        if len(ends) < 2:
            continue
        stride = Counter(b - a for a, b in zip(ends, ends[1:])).most_common(1)[0][0]
        for end in range(ends[0] % stride, len(raw) + 1, stride):
            start = end - length
            if start < 0 or taken & set(range(start, end)) or _text(raw, start, end) is None:
                continue
            out.append((start, end))
            taken.update(range(start, end))
    return sorted(out)


def main() -> None:
    romfs = Path(sys.argv[1]) if len(sys.argv) > 1 else REPO / "original_assets" / "romfs"
    dest = REPO / "work" / "tables"
    dest.mkdir(parents=True, exist_ok=True)
    for name in FILES:
        raw = (romfs / "GameData" / name).read_bytes()
        out = [{"off": s, "len": e - s, "ja": _text(raw, s, e)} for s, e in fields(raw)]
        (dest / f"{name}.json").write_text(json.dumps(out, ensure_ascii=False, indent=0), encoding="utf-8")
        print(f"{name}: {len(out)} fields")


if __name__ == "__main__":
    main()
