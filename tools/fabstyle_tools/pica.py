"""3DS (PICA200) textures of G1T files: decoding to RGBA rows and Zakuro texture pack names.

G1T format byte -> PICA format number (the number Zakuro puts in pack file names), found by
matching CityHash64 of the raw data against Zakuro's own texture hash list. Rows come in memory
order, the order of Zakuro's texture dumps and packs: row 0 is the bottom of the picture.
"""
import struct

from .cityhash import cityhash64

# G1T format byte: (PICA format number, bits per pixel)
G1T_FORMATS = {
    0x09: (0, 32),   # RGBA8
    0x45: (1, 24),   # RGB8
    0x3C: (2, 16),   # RGBA5551
    0x3D: (4, 16),   # RGBA4
    0x3B: (3, 16),   # RGB565 (the sound settings' labels: the game draws them as RGB565)
    0x103B: (5, 16), # LA8, not a G1T byte: the layout archives' LA8 pictures (see layout.py)
    0x44: (11, 4),   # A4
    0x47: (12, 4),   # ETC1
    0x48: (13, 8),   # ETC1A4
}

_MORTON = [0] * 64
for _y in range(8):
    for _x in range(8):
        _m = 0
        for _b in range(3):
            _m |= ((_x >> _b) & 1) << (2 * _b) | ((_y >> _b) & 1) << (2 * _b + 1)
        _MORTON[_m] = _y * 8 + _x  # texel index inside a tile, by Morton order


_ETC_MODS = ((2, 8), (5, 17), (9, 29), (13, 42), (18, 60), (24, 80), (33, 106), (47, 183))


class Texture:
    """One texture of a G1T file: where its data sits, so an edited copy can be hashed."""

    def __init__(self, index: int, width: int, height: int, g1t_format: int, data: bytes):
        self.index, self.width, self.height = index, width, height
        self.g1t_format, self.data = g1t_format, data
        self.pica_format = G1T_FORMATS[g1t_format][0]

    def bytes_hash(self) -> str:
        """Hash of the raw texture data, 16 hex digits."""
        return "%016X" % cityhash64(self.data)

    def pack_name(self) -> str:
        """File name Zakuro looks for in a texture pack (and gives this texture in its dumps)."""
        return f"tex1_{self.width}x{self.height}_{rows_hash(self)}_{self.pica_format}_mip0.png"


def g1t_textures(raw: bytes) -> list[Texture]:
    """The textures of a G1T file whose format is known (others are skipped; index keeps place)."""
    if raw[:4] != b"GT1G":
        raise ValueError("not a G1T file")
    table, count = struct.unpack_from("<II", raw, 0x0C)
    out = []
    for i in range(count):
        off = table + struct.unpack_from("<I", raw, table + 4 * i)[0]
        fmt, dims, extended = raw[off + 1], raw[off + 2], raw[off + 7]
        if fmt not in G1T_FORMATS:
            continue
        w, h = 1 << (dims & 0x0F), 1 << (dims >> 4)
        start = off + 8 + (struct.unpack_from("<I", raw, off + 8)[0] if extended else 0)
        size = w * h * G1T_FORMATS[fmt][1] // 8
        out.append(Texture(i, w, h, fmt, raw[start:start + size]))
    return out


def _etc1_block(word: int, alpha: int | None) -> list[tuple[int, int, int, int]]:
    """16 texels (x * 4 + y order, as ETC1 stores them) of one ETC1 block."""
    hi = word >> 32
    lo = word & 0xFFFFFFFF
    diff, flip = (hi >> 1) & 1, hi & 1
    if diff:
        r1, g1, b1 = (hi >> 27) & 31, (hi >> 19) & 31, (hi >> 11) & 31
        dr, dg, db = ((hi >> 24) & 7), ((hi >> 16) & 7), ((hi >> 8) & 7)
        dr, dg, db = (d - 8 if d > 3 else d for d in (dr, dg, db))
        r2, g2, b2 = r1 + dr, g1 + dg, b1 + db
        c1 = tuple((v << 3) | (v >> 2) for v in (r1, g1, b1))
        c2 = tuple(((v & 31) << 3) | ((v & 31) >> 2) for v in (r2, g2, b2))
    else:
        c1 = tuple(((hi >> s) & 15) * 17 for s in (28, 20, 12))
        c2 = tuple(((hi >> s) & 15) * 17 for s in (24, 16, 8))
    t1, t2 = (hi >> 5) & 7, (hi >> 2) & 7
    out = []
    for x in range(4):
        for y in range(4):
            k = x * 4 + y
            second = (y >= 2) if flip else (x >= 2)
            base, table = (c2, t2) if second else (c1, t1)
            m = _ETC_MODS[table][(lo >> k) & 1]
            if (lo >> (k + 16)) & 1:
                m = -m
            a = 255 if alpha is None else ((alpha >> (k * 4)) & 15) * 17
            out.append(tuple(min(255, max(0, c + m)) for c in base) + (a,))
    return out


def decode(tex: Texture) -> list[bytearray]:
    """RGBA8 rows of the texture in memory order (row 0 is the bottom of the picture)."""
    w, h, fmt, d = tex.width, tex.height, tex.pica_format, tex.data
    rows = [bytearray(w * 4) for _ in range(h)]

    def put(x, y, px):
        rows[y][x * 4:x * 4 + 4] = bytes(px)

    if fmt in (12, 13):
        step = 16 if fmt == 13 else 8
        pos = 0
        for ty in range(0, h, 8):
            for tx in range(0, w, 8):
                for sub in range(4):  # 4x4 blocks in Z order inside the 8x8 tile
                    bx, by = tx + (sub & 1) * 4, ty + (sub >> 1) * 4
                    alpha = struct.unpack_from("<Q", d, pos)[0] if fmt == 13 else None
                    word = struct.unpack_from("<Q", d, pos + step - 8)[0]
                    pos += step
                    for k, px in enumerate(_etc1_block(word, alpha)):
                        put(bx + k // 4, by + k % 4, px)
        return rows

    bpp = G1T_FORMATS[tex.g1t_format][1]
    for ty in range(0, h, 8):
        for tx in range(0, w, 8):
            tile = (ty // 8 * (w // 8) + tx // 8) * 64
            for m in range(64):
                i = tile + m
                p = _MORTON[m]
                x, y = tx + p % 8, ty + p // 8
                if fmt == 0:
                    a, b, g, r = d[i * 4:i * 4 + 4]
                    px = (r, g, b, a)
                elif fmt == 1:
                    b, g, r = d[i * 3:i * 3 + 3]
                    px = (r, g, b, 255)
                elif fmt in (2, 3, 4):
                    v = d[i * 2] | d[i * 2 + 1] << 8
                    if fmt == 3:
                        px = ((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31, 255)
                    elif fmt == 2:
                        px = tuple(((v >> s) & 31) * 255 // 31 for s in (11, 6, 1)) + (255 * (v & 1),)
                    else:
                        px = tuple(((v >> s) & 15) * 17 for s in (12, 8, 4, 0))
                elif fmt == 5:
                    a, lum = d[i * 2], d[i * 2 + 1]
                    px = (lum, lum, lum, a)
                else:  # A4
                    n = (d[i // 2] >> (4 * (i & 1))) & 15
                    px = (0, 0, 0, n * 17)
                put(x, y, px)
    return rows


def _raw_rows(tex: Texture) -> list[bytes]:
    """Untiled texel bytes as stored, row by row in memory order (formats up to RGBA4)."""
    bpt = G1T_FORMATS[tex.g1t_format][1] // 8
    w, h = tex.width, tex.height
    rows = [bytearray(w * bpt) for _ in range(h)]
    for ty in range(0, h, 8):
        for tx in range(0, w, 8):
            tile = (ty // 8 * (w // 8) + tx // 8) * 64
            for m in range(64):
                p = _MORTON[m]
                i = (tile + m) * bpt
                x = tx + p % 8
                rows[ty + p // 8][x * bpt:x * bpt + bpt] = tex.data[i:i + bpt]
    return [bytes(r) for r in rows]


def rows_hash(tex: Texture) -> str:
    """The hash Zakuro names dumped textures by: rows from the top of the picture, texels as
    stored for RGBA8..RGBA4 and decoded to RGBA8 for the other formats. 16 hex digits."""
    rows = _raw_rows(tex) if tex.pica_format <= 4 else [bytes(r) for r in decode(tex)]
    return "%016X" % cityhash64(b"".join(reversed(rows)))
