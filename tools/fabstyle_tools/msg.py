"""Codec for the game's message files (romfs/Msg/msgsec*.dat).

Layout: u16 LE count N, N u16 LE absolute offsets (first == 2 + 2N, non-decreasing, <= len),
string i = data[off[i]:off[i+1]], the last runs to the end. A file is at most 65535 bytes.

Text: Shift-JIS (cp932). Two-byte lead bytes 0x81..0x9F and 0xE0..0xFC.
0x1B 0x48 = hiragana mode, 0x1B 0x4B = katakana mode; a string starts in hiragana mode.
A single byte 0xA1..0xDF is a half-width kana shown as full-width hiragana (H mode) or
full-width katakana (K mode); a following 0xDE/0xDF byte is its voiced mark and combines with it.
Bytes 0x00..0x1F other than the 0x1B pair are control bytes.
"""
from __future__ import annotations

import hashlib
import re
import struct
import unicodedata

from . import lang

MAX_SIZE = 0xFFFF
_PH = re.compile(r"\{[0-9A-F]{2}(?:[0-9A-F]{2})?\}")


class MsgError(ValueError):
    """A message file or text that cannot be read or written."""


def parse(data: bytes) -> list[bytes]:
    """Split a message file into its raw strings; MsgError on a bad header or offsets."""
    if len(data) < 2:
        raise MsgError("file too short for header")
    n = struct.unpack_from("<H", data, 0)[0]
    if len(data) < 2 + 2 * n:
        raise MsgError("file too short for offset table")
    offsets = list(struct.unpack_from(f"<{n}H", data, 2))
    if n > 0 and offsets[0] != 2 + 2 * n:
        raise MsgError("first offset does not match header size")
    for i in range(n):
        if offsets[i] > len(data):
            raise MsgError(f"offset {offsets[i]} exceeds file length {len(data)}")
        if i > 0 and offsets[i] < offsets[i - 1]:
            raise MsgError("offsets are not non-decreasing")
    strings: list[bytes] = []
    for i in range(n):
        end = offsets[i + 1] if i + 1 < n else len(data)
        strings.append(data[offsets[i]:end])
    return strings


def build(strings: list[bytes]) -> bytes:
    """Inverse of parse; MsgError when the file would exceed MAX_SIZE bytes."""
    n = len(strings)
    offsets: list[int] = [2 + 2 * n]
    for s in strings:
        offsets.append(offsets[-1] + len(s))
    total = offsets[-1]
    if total > MAX_SIZE:
        raise MsgError(f"file size {total} exceeds maximum {MAX_SIZE}")
    return struct.pack("<H", n) + struct.pack(f"<{n}H", *offsets[:n]) + b"".join(strings)


def _kana(hw: str, katakana: bool) -> str:
    """Half-width kana (with optional voiced mark) -> full-width katakana or hiragana."""
    full = unicodedata.normalize("NFKC", hw)
    if katakana:
        return full
    return "".join(chr(ord(c) - 0x60) if 0x30A1 <= ord(c) <= 0x30F6 else c for c in full)


def to_text(raw: bytes) -> str:
    """Readable text: mode codes -> "{1B48}"/"{1B4B}" (and switch mode), 0x0A -> "\\n",
    other control bytes -> "{XX}", 0x20..0x7E as ASCII, half-width kana per mode via _kana
    (consume a following 0xDE/0xDF with it), two-byte Shift-JIS via cp932
    (an undecodable pair -> "{XXXX}", an unknown single byte -> "{XX}"). Hex upper-case.
    Example: bytes.fromhex("babacfc3dec91b4bbe1b48815b05") -> "ここまでの{1B4B}セ{1B48}ー{05}"."""
    result: list[str] = []
    i = 0
    katakana = False
    while i < len(raw):
        b = raw[i]
        if b == 0x1B and i + 1 < len(raw) and raw[i + 1] in (0x48, 0x4B):
            katakana = raw[i + 1] == 0x4B
            result.append("{1B4B}" if katakana else "{1B48}")
            i += 2
        elif b == 0x0A:
            result.append("\n")
            i += 1
        elif 0x20 <= b <= 0x7E:
            result.append(chr(b))
            i += 1
        elif 0xA1 <= b <= 0xDF:
            n = 2 if i + 1 < len(raw) and raw[i + 1] in (0xDE, 0xDF) and b not in (0xDE, 0xDF) else 1
            result.append(_kana(raw[i:i + n].decode("cp932"), katakana))
            i += n
        elif (0x81 <= b <= 0x9F) or (0xE0 <= b <= 0xFC):
            if i + 1 < len(raw):
                try:
                    result.append(raw[i:i + 2].decode("cp932"))
                except UnicodeDecodeError:
                    result.append("{%04X}" % (b * 256 + raw[i + 1]))
                i += 2
            else:
                result.append("{%02X}" % b)
                i += 1
        else:
            result.append("{%02X}" % b)
            i += 1
    return "".join(result)


def from_text(text: str) -> bytes:
    """For English: placeholders back to bytes, "\\n" -> 0x0A, ASCII 0x20..0x7E as is,
    any other char as full-width cp932 (never half-width kana); accented letters as the symbols
    of lang.py; MsgError if not encodable."""
    try:
        text = lang.narrow(text)
    except ValueError as e:
        raise MsgError(str(e)) from e
    result = bytearray()
    i = 0
    while i < len(text):
        m = _PH.match(text, i)
        if m:
            result.extend(bytes.fromhex(m.group()[1:-1]))
            i = m.end()
        elif text[i] == "\n":
            result.append(0x0A)
            i += 1
        elif 0x20 <= ord(text[i]) <= 0x7E:
            result.append(ord(text[i]))
            i += 1
        else:
            try:
                result.extend(text[i].encode("cp932"))
            except UnicodeEncodeError:
                raise MsgError(f"character {text[i]!r} not encodable in cp932") from None
            i += 1
    return bytes(result)


def placeholders(text: str) -> list[str]:
    """All {XX} / {XXXX} tokens of text, in order."""
    return _PH.findall(text)


def has_japanese(text: str) -> bool:
    """True if text holds kana or kanji (U+3040..U+30FF, U+3400..U+9FFF, U+FF66..U+FF9F)."""
    return any(0x3040 <= ord(c) <= 0x30FF or 0x3400 <= ord(c) <= 0x9FFF or 0xFF66 <= ord(c) <= 0xFF9F
               for c in text)


def src_hash(raw: bytes) -> str:
    """First 8 hex chars of the sha1 of raw."""
    return hashlib.sha1(raw).hexdigest()[:8]
