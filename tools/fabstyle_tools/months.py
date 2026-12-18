"""Month names (Jan..Dec) where the game shows the month as a number.

Two places draw the month with digits:

- the date window over the game (UI/DateWindow.g1t): a widget draws year, month tens and month
  ones from texture 2, a strip of ten 10-pixel digits. Here the strip grows from 128 to 512
  pixels, with the twelve names in 32-pixel cells after the digits, and the widget's month code
  (in code.bin) shows the month's cell where the two digits were.
- the screen that starts each month (MyRoom/StartMonth.g1t): sprites with 64x64 digits. Here
  twelve 128x64 pictures with the names come after the file's 15 textures, and the scene shows
  the month's picture where the digits were.

The panels' "Mo." labels go (labels.json); the names take their place. The names are drawn with
the label font in the digits' colours; nothing of the game is stored here.
"""
import json
import struct

from . import buttons, pica

FILE = "ui/months.json"  # in the translations: {"names": [twelve names, January first]}

DATE_WINDOW = "/UI/DateWindow.g1t"
START_MONTH = "/MyRoom/StartMonth.g1t"
STRIP = 2          # DateWindow texture with the digits
STRIP_W = 512      # its new width
CELL0, CELL = 128, 32  # first name cell and cell width in the strip
INK_DATE = (115, 115, 115, 255)
PAPER_DATE = (246, 238, 238, 255)
INK_START = (115, 113, 119, 255)
START_COUNT = 15   # textures in StartMonth.g1t; the names are 15..26
NAME_W, NAME_H = 128, 64

# code.bin changes: (offset in code.bin, word there in the game, our word). The date widget's
# update (0x1B275C) asks the month (0..11) and, from 0x1B2798, set the digits' cells; ours
# sets the ones sprite (at +0xEC: screen x/w at +0x1C/+0x20, cell x/w at +0x30/+0x34) to the
# name's cell, 32 wide, where the tens digit starts, and hides the tens sprite.
_DATE_CODE = [
    (0x0B2798, 0xE59F206C, 0xE2843C01),  # add  r3, r4, #0x100
    (0x0B279C, 0xE2801001, 0xE1A01280),  # mov  r1, r0, lsl #5      month * 32
    (0x0B27A0, 0xE3A03F47, 0xE2811080),  # add  r1, r1, #0x80       + first name cell
    (0x0B27A4, 0xE080C192, 0xE1C311BC),  # strh r1, [r3, #0x1c]     ones: cell x
    (0x0B27A8, 0xE1B001A0, 0xE3A02020),  # mov  r2, #0x20
    (0x0B27AC, 0xE260C000, 0xE1C322B0),  # strh r2, [r3, #0x20]     ones: cell width
    (0x0B27B0, 0xE08CC10C, 0xE1C320BC),  # strh r2, [r3, #0xc]      ones: width on screen
    (0x0B27B4, 0xE081108C, 0xE1D41CBC),  # ldrh r1, [r4, #0xcc]     tens: x on screen
    (0x0B27B8, 0xE0811101, 0xE1C310B8),  # strh r1, [r3, #8]        ones: x on screen
    (0x0B27BC, 0xE1A01081, 0xE5D410C2),  # ldrb r1, [r4, #0xc2]
    (0x0B27C0, 0xE18310B4, 0xE3C11001),  # bic  r1, r1, #1          tens hidden
    (0x0B27C4, 0x0A00000C, 0xE5C410C2),  # strb r1, [r4, #0xc2]
    (0x0B27C8, 0xE0812092, 0xE8BD8010),  # pop  {r4, pc}
]
# StartMonth scene setup (0x200E40..): the month's sprites. Ours always hides the tens digit,
# puts the ones sprite at the tens' x and gives it picture 15 + month (0..11).
_NOP = 0xE320F000
_START_CODE = [
    (0x100ED8, 0x2A000002, _NOP),        # tens hidden for every month (was: below 10)
    (0x100EE8, 0xE59F10F8, 0xE286000F),  # add  r0, r6, #15         picture of the month
    (0x100EEC, 0xE2860001, _NOP),
    (0x100EF4, 0xE0812091, _NOP),
    (0x100EFC, 0xE1A011A1, _NOP),
    (0x100F00, 0xE2611000, _NOP),
    (0x100F04, 0xE0811101, _NOP),
    (0x100F08, 0xE0800081, _NOP),
    (0x100F0C, 0xE2800001, _NOP),
    (0x100F18, 0xE3A010D3, 0xE3A010B5),  # mov  r1, #0xb5           at the tens' x
]
CODE = _DATE_CODE + _START_CODE


class MonthError(ValueError):
    pass


def code_changes(code: bytes) -> list[tuple[int, bytes]]:
    """(offset, new bytes) for code.bin; MonthError when the program is not the one they were made for."""
    out = []
    for off, old, new in CODE:
        if struct.unpack_from("<I", code, off)[0] != old:
            raise MonthError(f"code.bin {off:#x} is not the instruction the month names replace")
        out.append((off, struct.pack("<I", new)))
    return out


# --- G1T files ---

def _entries(raw: bytes) -> list[bytes]:
    """Each texture's header and data, as stored."""
    if raw[:4] != b"GT1G":
        raise MonthError("not a G1T file")
    table, count = struct.unpack_from("<II", raw, 0x0C)
    offs = [table + struct.unpack_from("<I", raw, table + 4 * i)[0] for i in range(count)]
    ends = offs[1:] + [len(raw)]
    return [raw[a:b] for a, b in zip(offs, ends)]


def _g1t(raw: bytes, entries: list[bytes]) -> bytes:
    """raw's header with these textures (the per-texture flag words grow with zeros)."""
    count = len(entries)
    head = bytearray(raw[:0x1C]) + bytes(4 * count)
    table = len(head)
    offs, pos = [], 4 * count
    for e in entries:
        offs.append(pos)
        pos += len(e)
    out = head + b"".join(struct.pack("<I", o) for o in offs) + b"".join(entries)
    struct.pack_into("<III", out, 0x08, len(out), table, count)
    return bytes(out)


def _encode(fmt: int, w: int, h: int, upright: list[bytearray]) -> bytes:
    """Texel data (G1T format byte fmt: 0x09 RGBA8 or 0x3C RGBA5551) of an upright RGBA picture."""
    rows = upright[::-1]  # memory order: row 0 is the bottom
    bpt = 4 if fmt == 0x09 else 2
    out = bytearray(w * h * bpt)
    for ty in range(0, h, 8):
        for tx in range(0, w, 8):
            tile = (ty // 8 * (w // 8) + tx // 8) * 64
            for m in range(64):
                p = pica._MORTON[m]
                x, y = tx + p % 8, ty + p // 8
                r, g, b, a = rows[y][x * 4:x * 4 + 4]
                i = (tile + m) * bpt
                if fmt == 0x09:
                    out[i:i + 4] = bytes((a, b, g, r))
                else:
                    v = (r >> 3) << 11 | (g >> 3) << 6 | (b >> 3) << 1 | (1 if a >= 128 else 0)
                    out[i:i + 2] = struct.pack("<H", v)
    return bytes(out)


def _header(like: bytes, fmt: int, w: int, h: int) -> bytes:
    head = bytearray(like[:8])
    head[1] = fmt
    head[2] = (w.bit_length() - 1) | (h.bit_length() - 1) << 4
    head[7] = 0  # no extended header
    return bytes(head)


# --- drawing ---

def _canvas(w: int, h: int, colour=(0, 0, 0, 0)) -> list[bytearray]:
    return [bytearray(bytes(colour) * w) for _ in range(h)]


def _text(img, font, text, x0, x1, base, cap, ink, align="center"):
    """text with capitals cap pixels high, its baseline on row base, fitted between x0 and x1."""
    capshare = font["glyphs"]["H"]["h"] / font["em"]
    size = cap / capshare
    adv = buttons._text_width(font, text) / font["em"]
    room = x1 - x0
    squeeze = 1.0
    if adv * size > room:
        squeeze = max(buttons.MIN_SQUEEZE, room / (adv * size))
        if adv * size * squeeze > room:
            size = room / (adv * squeeze)
    mw, mh, mbase, mask = buttons.label_mask(font, text, size, squeeze)
    width = adv * size * squeeze
    ox = round(x0 if align == "left" else (x0 + x1) / 2 - width / 2)
    oy = base - mbase
    for y, mrow in enumerate(mask):
        if not 0 <= oy + y < len(img):
            continue
        r = img[oy + y]
        for x, a in enumerate(mrow):
            o = (ox + x) * 4
            if a <= 0 or not 0 <= o < len(r):
                continue
            ra = r[o + 3] / 255
            na = a + ra * (1 - a)
            for k in range(3):
                r[o + k] = round((ink[k] * a + r[o + k] * ra * (1 - a)) / na)
            r[o + 3] = round(na * 255)


def _shrink(big: list[bytearray], w: int, h: int, n: int) -> list[bytearray]:
    """n x n box average with alpha weighting, back to w x h."""
    out = _canvas(w, h)
    for y in range(h):
        for x in range(w):
            acc = [0.0] * 4
            for yy in range(y * n, y * n + n):
                row = big[yy]
                for xx in range(x * n, x * n + n):
                    r, g, b, a = row[xx * 4:xx * 4 + 4]
                    acc[0] += r * a; acc[1] += g * a; acc[2] += b * a; acc[3] += a
            if acc[3]:
                out[y][x * 4:x * 4 + 4] = bytes((round(acc[0] / acc[3]), round(acc[1] / acc[3]),
                                                 round(acc[2] / acc[3]), round(acc[3] / (n * n))))
    return out


def load(path) -> list[str]:
    names = json.loads(path.read_text(encoding="utf-8"))["names"]
    if len(names) != 12 or not all(isinstance(n, str) and n for n in names):
        raise MonthError(f"{path}: twelve month names are needed")
    return names


def strip(old: pica.Texture, font: dict, names: list[str]) -> tuple[list[bytearray], list[bytearray]]:
    """The date window's strip, STRIP_W wide: (upright RGBA at its size, upright at SCALE times)."""
    n = buttons.SCALE
    digits = pica.decode(old)[::-1]
    big = _canvas(STRIP_W * n, old.height * n)
    for y, row in enumerate(buttons._upscale(digits, old.width, old.height, n)):
        big[y][:len(row)] = row
    for m, name in enumerate(names):
        x0 = CELL0 + m * CELL
        for y in range(old.height * n):
            big[y][x0 * n * 4:(x0 + CELL) * n * 4] = bytes(PAPER_DATE) * (CELL * n)
        # the digits stand on rows 1..13: the names' capitals likewise, a little smaller
        _text(big, font, name, (x0 + 1) * n, (x0 + CELL - 1) * n, 12 * n, 10 * n, INK_DATE)
    small = _shrink(big, STRIP_W, old.height, n)
    for y in range(old.height):  # the digits stay exactly as they were
        small[y][:old.width * 4] = digits[y]
    return small, big


def name_picture(name: str, font: dict) -> tuple[list[bytearray], list[bytearray]]:
    """A month's picture for the month screen: (upright RGBA 128x64, upright at SCALE times)."""
    n = buttons.SCALE
    big = _canvas(NAME_W * n, NAME_H * n)
    # the 64x64 digits stand top left, rows 4..40; the names a little smaller, their baseline
    # higher so that a descender (p, y, g) stays on the panel
    _text(big, font, name, 2 * n, 100 * n, 35 * n, 24 * n, INK_START, align="left")
    return _shrink(big, NAME_W, NAME_H, n), big


def date_window(raw: bytes, font: dict, names: list[str]) -> tuple[bytes, pica.Texture, list[bytearray]]:
    """DateWindow.g1t with the wide strip: (file, its strip texture, the strip at SCALE times)."""
    entries = _entries(raw)
    old = {t.index: t for t in pica.g1t_textures(raw)}.get(STRIP)
    if old is None or (old.width, old.height, old.g1t_format) != (128, 16, 0x3C) or len(entries) != 4:
        raise MonthError("DateWindow.g1t is not the one the month names were made for")
    small, big = strip(old, font, names)
    entries[STRIP] = _header(entries[STRIP], 0x3C, STRIP_W, old.height) + _encode(0x3C, STRIP_W, old.height, small)
    out = _g1t(raw, entries)
    return out, pica.g1t_textures(out)[STRIP], big


def start_month(raw: bytes, font: dict, names: list[str]) -> tuple[bytes, list[tuple[pica.Texture, list[bytearray]]]]:
    """StartMonth.g1t with the twelve names after its textures: (file, [(texture, at SCALE times)])."""
    entries = _entries(raw)
    if len(entries) != START_COUNT or entries[1][1] != 0x09:
        raise MonthError("StartMonth.g1t is not the one the month names were made for")
    bigs = []
    for name in names:
        small, big = name_picture(name, font)
        entries.append(_header(entries[1], 0x09, NAME_W, NAME_H) + _encode(0x09, NAME_W, NAME_H, small))
        bigs.append(big)
    out = _g1t(raw, entries)
    textures = {t.index: t for t in pica.g1t_textures(out)}
    return out, [(textures[START_COUNT + m], bigs[m]) for m in range(12)]


def write(files: dict[str, bytes], names: list[str], romfs_dir, textures_dir) -> None:
    """The two files into romfs_dir and their new pictures, sharper, into the texture pack."""
    font = buttons.load_font()
    textures_dir.mkdir(parents=True, exist_ok=True)
    data, tex, big = date_window(files[DATE_WINDOW], font, names)
    dest = romfs_dir / DATE_WINDOW.lstrip("/")
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_bytes(data)
    pictures = [(tex, big)]
    data, named = start_month(files[START_MONTH], font, names)
    dest = romfs_dir / START_MONTH.lstrip("/")
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_bytes(data)
    pictures += named
    for t, img in pictures:
        (textures_dir / t.pack_name()).write_bytes(
            buttons.png_rgba(t.width * buttons.SCALE, t.height * buttons.SCALE, img[::-1]))
