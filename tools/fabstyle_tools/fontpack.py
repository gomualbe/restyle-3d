"""Font texture pack: the game's font atlas at 3x, for Zakuro's texture packs.

The atlas packs its glyphs with no margin, so an emulator drawing above 1x with smooth filtering
blends each glyph with its neighbour (grey lines in English spaces). A 3x copy with the glyphs in
the same places leaves that blending too thin to see. Built from the player's own dump: no game
picture is stored in the project.
"""
import hashlib
import struct
import zlib
from pathlib import Path

from . import lang, pica

FONT_PATH = "/UI/font.g1t"
FONT_SHA256 = "612ddbe65e05c553287d20dab3a9ba1e5e26273c49cde6fff80aca3fb47a7056"
# Names Zakuro gives the two atlas textures of the unmodified font (read from its texture dump).
PACK_NAMES = (
    "tex1_1024x1024_01EB3F808A76E3E8_11_mip0.png",
    "tex1_1024x1024_2FF8398DD25F8609_11_mip0.png",
)
SCALE = 3  # matches Zakuro at 3x resolution: a texel per screen pixel, so no blending at glyph edges
FORMAT_A4 = 0x44

# Position inside an 8x8 tile of pixel (x, y): Morton order, x in the even bits.
_MORTON = [sum(((x >> b) & 1) << (2 * b) | ((y >> b) & 1) << (2 * b + 1) for b in range(3))
           for y in range(8) for x in range(8)]


def g1t_textures(raw: bytes) -> list[tuple[int, int, int, bytes]]:
    """(width, height, format, data) of each texture of a G1T file."""
    if raw[:4] != b"GT1G":
        raise ValueError("not a G1T file")
    table, count = struct.unpack_from("<II", raw, 0x0C)
    out = []
    for i in range(count):
        off = table + struct.unpack_from("<I", raw, table + 4 * i)[0]
        fmt, dims = raw[off + 1], raw[off + 2]
        w, h = 1 << (dims >> 4), 1 << (dims & 0x0F)
        start = off + 8
        out.append((w, h, fmt, raw[start:start + w * h // 2]))
    return out


def decode_a4(data: bytes, w: int, h: int) -> bytes:
    """Alpha bytes (0..255), row by row from the top, of a 3DS tiled 4-bit alpha texture."""
    if len(data) < w * h // 2:
        raise ValueError("texture data is truncated")
    px = bytearray(w * h)
    tile = 0
    for ty in range(0, h, 8):
        for tx in range(0, w, 8):
            base = tile * 32
            for i, m in enumerate(_MORTON):
                b = data[base + (m >> 1)]
                v = (b >> 4) if m & 1 else (b & 0x0F)
                px[(ty + (i >> 3)) * w + tx + (i & 7)] = v * 17
            tile += 1
    return bytes(px)


def encode_a4(px: bytes, w: int, h: int) -> bytes:
    """Inverse of decode_a4."""
    out = bytearray(w * h // 2)
    tile = 0
    for ty in range(0, h, 8):
        for tx in range(0, w, 8):
            base = tile * 32
            for i, m in enumerate(_MORTON):
                v = px[(ty + (i >> 3)) * w + tx + (i & 7)] // 17
                out[base + (m >> 1)] |= v << 4 if m & 1 else v
            tile += 1
    return bytes(out)


# Each atlas holds the narrow letters from the space on, in cells of this size, row after row. The
# letters a, e, i, o, u leave the rows above ROOF empty (but for the dot of the i).
CELLS = (14, 16)
ROOF = (3, 4)
# the accents, 4 bits per pixel: (first row in the cell, first column, rows)
_GRAVE = ("9e3..", ".4e7.")
_ACUTE = ("..3e9", ".7e4.")
_ACCENT_AT = ((0, 4), (1, 5))


def accented(g1t: bytes) -> bytes:
    """The font with the accented letters of lang.ACCENTS over the symbols that stand for them."""
    if hashlib.sha256(g1t).hexdigest() != FONT_SHA256:
        raise ValueError("not the font the accented letters were drawn for")
    out = bytearray(g1t)
    table = struct.unpack_from("<I", g1t, 0x0C)[0]
    for n, (w, h, _fmt, data) in enumerate(g1t_textures(g1t)):
        px = bytearray(decode_a4(data, w, h))
        cell, (top, left) = CELLS[n], _ACCENT_AT[n]

        def row(ch: str, y: int) -> int:
            """Where row y of the letter's cell starts (row 0 of the data is the picture's bottom)."""
            i = ord(ch) - 0x20
            return (h - 1 - (i // (w // cell) * cell + y)) * w + i % (w // cell) * cell

        for letter, symbol in lang.ACCENTS.items():
            base = {"à": "a", "è": "e", "é": "e", "ì": "i", "ò": "o", "ù": "u"}[letter]
            for y in range(cell):
                src = row(base, y)
                keep = px[src:src + cell] if y >= ROOF[n] else bytes(cell)
                px[row(symbol, y):row(symbol, y) + cell] = keep
            for y, line in enumerate(_ACUTE if letter == "é" else _GRAVE):
                for x, v in enumerate(line):
                    if v != ".":
                        px[row(symbol, top + y) + left + x] = int(v, 16) * 17
        start = table + struct.unpack_from("<I", g1t, table + 4 * n)[0] + 8
        out[start:start + w * h // 2] = encode_a4(px, w, h)
    return bytes(out)


def png_alpha(alpha: bytes, w: int, h: int, scale: int) -> bytes:
    """A black RGBA PNG with this alpha, each pixel repeated scale x scale times."""
    pixel = [bytes((0, 0, 0, a)) * scale for a in range(256)]
    z = zlib.compressobj(6)
    body = []
    for y in range(h):
        row = b"\0" + b"".join(pixel[a] for a in alpha[y * w:(y + 1) * w])
        body.append(z.compress(row * scale))
    body.append(z.flush())

    def chunk(kind: bytes, payload: bytes) -> bytes:
        return (struct.pack(">I", len(payload)) + kind + payload
                + struct.pack(">I", zlib.crc32(kind + payload)))

    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", w * scale, h * scale, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", b"".join(body)) + chunk(b"IEND", b""))


def write_pack(g1t: bytes, textures_dir: Path, accents: bool = False) -> list[Path]:
    """Write the 3x atlas under textures_dir; nothing when the font is not the unmodified one.
    accents: g1t is accented()'s, whose textures have other names."""
    if not accents and hashlib.sha256(g1t).hexdigest() != FONT_SHA256:
        return []
    texs = g1t_textures(g1t)
    if len(texs) != len(PACK_NAMES) or any(t[2] != FORMAT_A4 for t in texs):
        raise ValueError("unexpected font atlas layout")
    textures_dir.mkdir(parents=True, exist_ok=True)
    written = []
    names = [t.pack_name() for t in pica.g1t_textures(g1t)] if accents else PACK_NAMES
    for name, (w, h, _fmt, data) in zip(names, texs):
        dest = textures_dir / name
        dest.write_bytes(png_alpha(decode_a4(data, w, h), w, h, SCALE))
        written.append(dest)
    return written

