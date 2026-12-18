"""English button pictures for Zakuro's texture packs, drawn from the player's own dump.

Each button texture holds the same button in three states, stacked. For every state the
Japanese label is found (pixels that stand out from the button face), painted over with the
face colours on either side of it, and the English label is drawn in its place with the label
font (M+ Rounded, SIL OFL), in the colour the Japanese label had. The picture is written at
SCALE times its size, like the font pack. No game picture is stored in the project: only the
texture's hash and its English label (translations/en/ui/buttons.json).
"""
import base64
import json
import struct
import zlib
from pathlib import Path

from . import pica

SCALE = 3  # Zakuro's default resolution: a texel per screen pixel
FONT_JSON = Path(__file__).with_name("labelfont.json")
INK_DARKER = 500   # label ink is at least this much darker than the face (lum 0..2550)
TEXT_DIFF = 60     # sum of |r|+|g|+|b| from the face colour that counts as label ink
LABEL_EM = 0.6     # label font size, as a share of the button height
MARGIN = 5         # 1x pixels kept free at each side of the label
MIN_SQUEEZE = 0.72  # narrowest the label font is squeezed before it is made smaller
STATES = 3         # each button texture: normal, pressed and disabled, stacked
SUPER = 3          # samples per output pixel side when shrinking the label font


class ButtonError(ValueError):
    pass


def load_font(path: Path = FONT_JSON) -> dict:
    font = json.loads(path.read_text(encoding="utf-8"))
    font["pixels"] = zlib.decompress(base64.b64decode(font["alpha"]))
    return font


def _text_width(font: dict, text: str) -> float:
    return sum(font["glyphs"][c]["advance"] for c in text)


def label_mask(font: dict, text: str, size: float, squeeze: float) -> tuple[int, int, int, list[list[float]]]:
    """Alpha (0..1) of text drawn with an em of size pixels, squeezed across by squeeze.
    Returns (width, height, baseline row, rows)."""
    if any(c not in font["glyphs"] for c in text):
        raise ButtonError(f"label has a character the label font lacks: {text!r}")
    s, sx = size / font["em"], size / font["em"] * squeeze
    g = font["glyphs"]
    top = min(g[c]["top"] for c in text if g[c]["h"]) * s
    bottom = max(g[c]["top"] + g[c]["h"] for c in text if g[c]["h"]) * s
    width = int(_text_width(font, text) * sx) + 2
    base = int(-top) + 1
    height = base + int(bottom) + 2
    rows = [[0.0] * width for _ in range(height)]
    aw, px = font["width"], font["pixels"]
    pen = 0.0
    step = 1.0 / SUPER
    for c in text:
        gl = g[c]
        if gl["w"] and gl["h"]:
            ox, oy = pen + gl["left"] * sx, base + gl["top"] * s
            for y in range(max(0, int(oy)), min(height, int(oy + gl["h"] * s) + 2)):
                row = rows[y]
                for x in range(max(0, int(ox)), min(width, int(ox + gl["w"] * sx) + 2)):
                    total = 0
                    for j in range(SUPER):
                        v = int((y + (j + 0.5) * step - oy) / s)
                        if not 0 <= v < gl["h"]:
                            continue
                        line = (gl["y"] + v) * aw + gl["x"]
                        for i in range(SUPER):
                            u = int((x + (i + 0.5) * step - ox) / sx)
                            if 0 <= u < gl["w"]:
                                total += px[line + u]
                    row[x] = min(1.0, row[x] + total / (255 * SUPER * SUPER))
        pen += gl["advance"] * sx
    return width, height, base, rows


def _bands(img: list[bytearray], w: int) -> list[tuple[int, int, int, int]]:
    """(top, bottom, left, right) of each button, inclusive, in an upright picture."""
    opaque = [any(r[x * 4 + 3] > 128 for x in range(w)) for r in img]
    bands, y = [], 0
    while y < len(img):
        if opaque[y]:
            y0 = y
            while y < len(img) and opaque[y]:
                y += 1
            if y - y0 >= 10:
                mid = img[(y0 + y) // 2]
                xs = [x for x in range(w) if mid[x * 4 + 3] > 128]
                bands.append((y0, y - 1, xs[0], xs[-1]))
        y += 1
    if len(bands) == 1:  # the three states touch: split the run in three equal buttons
        top, bottom, left, right = bands[0]
        step = (bottom - top + 1) / STATES
        bands = [(top + round(i * step), top + round((i + 1) * step) - 1, left, right) for i in range(STATES)]
    return bands


def _clean_band(img: list[bytearray], band: tuple[int, int, int, int]) -> dict | None:
    """Paint over the label of one button; return where it was and its ink colours."""
    top, bottom, left, right = band
    x0, x1 = left + 2, right - 3  # inside the outline (the right side also has a shadow)
    lum = lambda p: p[0] * 3 + p[1] * 6 + p[2]
    ink, box = [], None
    face, refs = {}, {}
    for y in range(top + 3, bottom - 2):
        r = img[y]
        # a light pixel of the row as reference (labels are dark and may fill half of it)
        row = sorted((r[x * 4:x * 4 + 3] for x in range(x0, x1 + 1)), key=lum)
        ref = row[len(row) * 3 // 5]
        refs[y] = ref
        dark = []
        for x in range(x0, x1 + 1):
            d = sum(abs(r[x * 4 + k] - ref[k]) for k in range(3))
            if d > TEXT_DIFF and lum(r[x * 4:x * 4 + 3]) < lum(ref) - INK_DARKER:  # labels are dark
                ink.append((d, y, x))
                dark.append(x)
        # the face colour of the row: the middle of its pixels away from the label (also its soft
        # edges: anything a bit darker than the reference, and the pixel either side of that)
        soft = {x for x in range(x0, x1 + 1) if lum(r[x * 4:x * 4 + 3]) < lum(ref) - 60}
        near = soft | {x - 1 for x in soft} | {x + 1 for x in soft}
        plain = sorted((r[x * 4:x * 4 + 3] for x in range(x0, x1 + 1) if x not in near), key=lum)
        face[y] = tuple(plain[len(plain) // 2]) if plain else tuple(ref)
    # the button's outline and shading make whole columns dark: not the label (long horizontal
    # strokes of a label can fill a whole row, so rows are kept)
    rows_n = (bottom - 2) - (top + 3)
    per_col = {}
    for _, y, x in ink:
        per_col[x] = per_col.get(x, 0) + 1
    ink = [e for e in ink if per_col[e[2]] <= 0.6 * rows_n]
    if len(ink) < 8:
        return None
    box = (min(e[2] for e in ink), min(e[1] for e in ink), max(e[2] for e in ink), max(e[1] for e in ink))
    bx0, by0, bx1, by1 = box
    # ink colour: the darkest quarter of the label pixels; glow: pixels lighter than the face
    ink.sort(key=lambda e: lum(img[e[1]][e[2] * 4:e[2] * 4 + 3]))
    strong = ink[:max(1, len(ink) // 4)]
    colour = tuple(sum(img[y][x * 4 + k] for _, y, x in strong) // len(strong) for k in range(3))
    glow = []
    ex0, ex1 = max(x0, bx0 - 3), min(x1, bx1 + 3)
    ey0, ey1 = max(top + 3, by0 - 2), min(bottom - 3, by1 + 2)
    for y in range(ey0, ey1 + 1):
        r = img[y]
        for x in range(ex0, ex1 + 1):
            p = r[x * 4:x * 4 + 3]
            if lum(p) > lum(face[y]) + 150:
                glow.append(tuple(p))
    glow_colour = tuple(sum(p[k] for p in glow) // len(glow) for k in range(3)) if len(glow) > len(ink) // 6 else None
    # fill in only the label's pixels (and their soft edges) from the face around them: the
    # face's own gloss and shading stay as they are
    hole = set()
    for y in range(ey0, ey1 + 1):
        r = img[y]
        for x in range(ex0, ex1 + 1):
            if lum(r[x * 4:x * 4 + 3]) < lum(refs[y]) - 60:
                hole |= {(y + dy, x + dx) for dy in (-1, 0, 1) for dx in (-1, 0, 1)
                         if ey0 <= y + dy <= ey1 and x0 <= x + dx <= x1}
    for y, x in hole:
        img[y][x * 4:x * 4 + 3] = bytes(face[y])
    for _ in range(40):
        for y, x in hole:
            nb = [(y + dy, x + dx) for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1))]
            nb = [(yy, xx) for yy, xx in nb if (yy, xx) in hole or (x0 <= xx <= x1 and top + 2 <= yy <= bottom - 3)]
            if nb:
                img[y][x * 4:x * 4 + 3] = bytes(sum(img[yy][xx * 4 + k] for yy, xx in nb) // len(nb)
                                                for k in range(3))
    return {"box": (bx0, by0, bx1, by1), "colour": colour, "glow": glow_colour,
            "width": right - left + 1 - 2 * MARGIN, "centre_x": (bx0 + bx1) / 2,
            "height": bottom - top + 1}


def _upscale(img: list[bytearray], w: int, h: int, n: int) -> list[bytearray]:
    """Bilinear n times enlargement of an RGBA picture (texel centres kept)."""
    def taps(size: int, i: int) -> tuple[int, int, float]:
        f = (i + 0.5) / n - 0.5
        a = max(0, min(size - 1, int(f // 1)))
        b = min(size - 1, a + 1)
        t = min(1.0, max(0.0, f - a))
        return a * 4, b * 4, t
    xt = [taps(w, i) for i in range(w * n)]
    out = []
    for j in range(h * n):
        ya, yb, ty = taps(h, j)
        ra, rb = img[ya // 4], img[yb // 4]
        row = [round(ra[k] + (rb[k] - ra[k]) * ty) for k in range(w * 4)] if ty else list(ra)
        line = bytearray(w * n * 4)
        for i, (a, b, t) in enumerate(xt):
            o = i * 4
            if t:
                for k in range(4):
                    line[o + k] = round(row[a + k] + (row[b + k] - row[a + k]) * t)
            else:
                line[o:o + 4] = bytes(row[a:a + 4])
        out.append(line)
    return out


def _blend(img: list[bytearray], mask: list[list[float]], ox: int, oy: int, colour: tuple) -> None:
    for y, mrow in enumerate(mask):
        if not 0 <= oy + y < len(img):
            continue
        r = img[oy + y]
        for x, a in enumerate(mrow):
            if a <= 0 or not 0 <= (ox + x) * 4 < len(r):
                continue
            o = (ox + x) * 4
            for k in range(3):
                r[o + k] = round(r[o + k] + (colour[k] - r[o + k]) * a)


def _grow(mask: list[list[float]], radius: int) -> list[list[float]]:
    h, w = len(mask), len(mask[0])
    out = [[0.0] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            out[y][x] = max(mask[yy][xx] for yy in range(max(0, y - radius), min(h, y + radius + 1))
                            for xx in range(max(0, x - radius), min(w, x + radius + 1)))
    return out


def draw_button(tex: pica.Texture, text: str, font: dict) -> tuple[int, int, list[bytearray]]:
    """The texture redrawn with an English label, SCALE times larger, rows in memory order."""
    img = pica.decode(tex)[::-1]  # upright
    labels = [_clean_band(img, b) for b in _bands(img, tex.width)]
    labels = [lb for lb in labels if lb]
    if not labels:
        raise ButtonError(f"no label found in texture {tex.index}")
    big = _upscale(img, tex.width, tex.height, SCALE)
    adv = _text_width(font, text) / font["em"]
    cap = font["glyphs"]["H"]["h"] / font["em"]
    # one size for every button of the same height, whatever the Japanese label looked like
    label_size = labels[0]["height"] * LABEL_EM * SCALE
    for lb in labels:
        bx0, by0, bx1, by1 = lb["box"]
        size = label_size
        room = lb["width"] * SCALE
        squeeze = 1.0
        if adv * size > room:
            squeeze = max(MIN_SQUEEZE, room / (adv * size))
            if adv * size * squeeze > room:
                size = room / (adv * squeeze)
        w, h, base, mask = label_mask(font, text, size, squeeze)
        ox = round(lb["centre_x"] * SCALE + SCALE / 2 - adv * size * squeeze / 2)
        oy = round(((by0 + by1 + 1) / 2) * SCALE + cap * size / 2) - base
        if lb["glow"]:
            _blend(big, _grow(mask, SCALE - 1), ox, oy, lb["glow"])
        _blend(big, mask, ox, oy, lb["colour"])
    return tex.width * SCALE, tex.height * SCALE, big[::-1]


def png_rgba(w: int, h: int, rows: list[bytearray]) -> bytes:
    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    raw = b"".join(b"\0" + bytes(r) for r in rows)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def load_labels(path: Path) -> list[dict]:
    return json.loads(path.read_text(encoding="utf-8"))["buttons"]


def write_pack(files: dict[str, bytes], labels: list[dict], textures_dir: Path,
               progress=lambda done, total: None) -> list[Path]:
    """Draw every labelled button found in files (romfs path -> G1T bytes) into textures_dir.
    A texture whose data differs from the one the label was made for is a ButtonError."""
    font = load_font()
    textures_dir.mkdir(parents=True, exist_ok=True)
    cache, out = {}, []
    for n, lb in enumerate(labels):
        progress(n, len(labels))
        if lb["file"] not in files:
            raise ButtonError(f"{lb['file']} is not in the dump")
        if lb["file"] not in cache:
            try:
                cache[lb["file"]] = {t.index: t for t in pica.g1t_textures(files[lb["file"]])}
            except (ValueError, struct.error) as e:
                raise ButtonError(f"{lb['file']}: {e}") from e
        tex = cache[lb["file"]].get(lb["index"])
        if tex is None or tex.bytes_hash() != lb["src"]:
            raise ButtonError(f"{lb['file']} texture {lb['index']} is not the one the label was made for")
        w, h, rows = draw_button(tex, lb["en"], font)
        path = textures_dir / tex.pack_name()
        path.write_bytes(png_rgba(w, h, rows))
        out.append(path)
    return out
