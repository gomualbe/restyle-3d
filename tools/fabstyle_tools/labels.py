"""English text drawn into game pictures (menu labels, headings, HUD words) for Zakuro's texture packs.

Each label is a box in a texture (upright texel coordinates, x0 y0 x1 y1, end exclusive) and its
English. Inside the box, a texel is Japanese text when it stands out from the background, which
is taken from the ring of texels around the (tight) box. Text texels are filled in from the
background around them, then the English is drawn with the label font in the text's own colour,
with its outline when it had one. Pictures are written SCALE times larger, like the button pack.
Only hashes, boxes and English are stored in the project (translations/en/ui/labels.json).
"""
import json
import struct
from pathlib import Path

from . import buttons, layout, pica

SCALE = buttons.SCALE
TEXT_DIST = 90     # RGBA distance from the background that counts as text
SOFT_DIST = 30     # ...and the soft edge around it
WIDE = 12          # texels either side of a box that also count for its background
PAD = 2            # texels around a box that form its border ring
CAP = 0.62         # English capital height, as a share of the box height
MIN_SQUEEZE = 0.7


class LabelError(ValueError):
    pass


def _px(img, x, y):
    o = x * 4
    r = img[y]
    a = r[o + 3]
    # premultiplied, so a transparent texel's leftover colour does not count
    return (r[o] * a // 255, r[o + 1] * a // 255, r[o + 2] * a // 255, a)


def _dist(p, q):
    return sum(abs(p[k] - q[k]) for k in range(4))


def _region(img, w, h, box):
    x0, y0, x1, y1 = box
    return max(0, x0 - PAD), max(0, y0 - PAD), min(w, x1 + PAD), min(h, y1 + PAD)


def _background(img, region, w):
    """Background guess for every texel of the region: the most common colour of its row, over the
    region and WIDE texels either side (a row of a label can be mostly ink)."""
    rx0, ry0, rx1, ry1 = region
    bg = {}
    for y in range(ry0, ry1):
        bins = {}
        opaque = sum(img[y][x * 4 + 3] >= 128 for x in range(rx0, rx1)) * 2 >= rx1 - rx0
        for x in range(max(0, rx0 - WIDE), min(w, rx1 + WIDE)):
            p = _px(img, x, y)
            if opaque and p[3] < 128:  # a panel's row: the transparent texels beside it do not count
                continue
            bins.setdefault(tuple(c >> 5 for c in p), []).append(p)
        common = max(bins.values(), key=len)
        colour = tuple(sum(p[k] for p in common) / len(common) for k in range(4))
        for x in range(rx0, rx1):
            bg[(x, y)] = colour
    return bg


def _ring_background(img, region, w, h):
    """Background guess from the ring of texels around a tight box: per row, its two ends when they
    look like the ring as a whole, else the ring's most common colour."""
    rx0, ry0, rx1, ry1 = region
    ring = [(x, y) for y in range(ry0, ry1) for x in range(rx0, rx1)
            if x < rx0 + PAD or x >= rx1 - PAD or y < ry0 + PAD or y >= ry1 - PAD]
    pts = [_px(img, x, y) for x, y in ring]
    if sum(p[3] >= 128 for p in pts) * 2 >= len(pts):
        pts = [p for p in pts if p[3] >= 128]
    bins = {}
    for p in pts:
        bins.setdefault(tuple(c >> 4 for c in p), []).append(p)
    common = max(bins.values(), key=len)
    whole = tuple(sum(p[k] for p in common) / len(common) for k in range(4))
    bg = {}
    for y in range(ry0, ry1):
        ends = [_px(img, x, y) for x in list(range(rx0, rx0 + PAD)) + list(range(rx1 - PAD, rx1))]
        if _dist(ends[0], ends[-1]) > TEXT_DIST / 2:  # ends disagree: keep those like the ring
            ends = [p for p in ends if _dist(p, whole) <= TEXT_DIST]
        colour = tuple(sum(p[k] for p in ends) / len(ends) for k in range(4)) if ends else whole
        for x in range(rx0, rx1):
            bg[(x, y)] = colour
    return bg


def text_mask(img, w, h, box, rows=False, dist=TEXT_DIST):
    """Texels of the box that are text (set of (x, y)) and the background guess of the region:
    from the ring around a tight box, or (rows=True, to find lines in a loose box) row by row."""
    region = _region(img, w, h, box)
    bg = _background(img, region, w) if rows else _ring_background(img, region, w, h)
    x0, y0, x1, y1 = box
    return {(x, y) for y in range(max(0, y0), min(h, y1)) for x in range(max(0, x0), min(w, x1))
            if _dist(_px(img, x, y), bg[(x, y)]) > dist
            and (bg[(x, y)][3] < 128 or img[y][x * 4 + 3] >= 128)}, bg  # no holes in an opaque panel


def find_lines(img, w, h, box, gap=1):
    """Tight boxes of the text lines in a box (rows without text split them), for authoring."""
    mask, _ = text_mask(img, w, h, box, rows=True)
    if not mask:
        return []
    rows = sorted({y for _, y in mask})
    lines, start, prev = [], rows[0], rows[0]
    for y in rows[1:] + [None]:
        if y is None or y - prev > gap:
            pts = [(x, yy) for x, yy in mask if start <= yy <= prev]
            if len(pts) >= 4:
                lines.append([min(p[0] for p in pts), start, max(p[0] for p in pts) + 1, prev + 1])
            if y is not None:
                start = y
        if y is not None:
            prev = y
    return lines


def _two_colours(img, pts):
    """Split texels into two colour groups (k-means, premultiplied RGBA): (group, group)."""
    col = {p: _px(img, *p) for p in pts}
    a = max(pts, key=lambda p: sum(col[p][:3]))
    b = max(pts, key=lambda p: _dist(col[p], col[a]))
    ca, cb = col[a], col[b]
    for _ in range(8):
        ga = [p for p in pts if _dist(col[p], ca) <= _dist(col[p], cb)]
        gb = [p for p in pts if _dist(col[p], ca) > _dist(col[p], cb)]
        if not ga or not gb:
            break
        ca = tuple(sum(col[p][k] for p in ga) / len(ga) for k in range(4))
        cb = tuple(sum(col[p][k] for p in gb) / len(gb) for k in range(4))
    return ga, gb, _dist(ca, cb)


def _colours(img, mask, bg):
    """(ink RGBA, outline RGBA or None) of the text texels. Outlined text has two clear colours,
    the outline's mostly on the edge of the text; plain text takes the texels that stand out most."""
    near = lambda p: [(p[0] + dx, p[1] + dy) for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))]
    mean = lambda pts: tuple(sum(img[y][x * 4 + k] for x, y in pts) // len(pts) for k in range(4))
    pts = sorted(mask)
    ring2 = [(dx, dy) for dx in range(-2, 3) for dy in range(-2, 3) if abs(dx) + abs(dy) <= 2]
    on_edge = lambda g: sum(any((x + dx, y + dy) not in mask for dx, dy in ring2) for x, y in g) / len(g)
    solid = [p for p in pts if img[p[1]][p[0] * 4 + 3] >= 200]  # not the soft edge
    if len(solid) >= 8:
        ga, gb, d = _two_colours(img, solid)
        if d > 150 and ga and gb and min(len(ga), len(gb)) >= len(solid) * 0.15:
            ink, glow = (ga, gb) if on_edge(ga) < on_edge(gb) else (gb, ga)
            if on_edge(glow) > on_edge(ink) + 0.15:
                return mean(ink), mean(glow)
    inner = [p for p in pts if all(q in mask for q in near(p))] or pts
    far = sorted(inner, key=lambda p: -_dist(_px(img, *p), bg[p]))[:max(1, len(inner) // 2)]
    return mean(far), None


def _fill(img, w, h, mask, region, bg):
    """Fill the text texels, and the soft texels around them, from the background around them
    (alpha included). Only texels that look like the background are copied from."""
    rx0, ry0, rx1, ry1 = region
    inside = lambda x, y: rx0 <= x < rx1 and ry0 <= y < ry1
    hole = set(mask)
    for _ in range(2):  # anti-aliased edges, a little closer to the background than text
        hole |= {(x + dx, y + dy) for x, y in hole for dx in (-1, 0, 1) for dy in (-1, 0, 1)
                 if inside(x + dx, y + dy) and _dist(_px(img, x + dx, y + dy), bg[(x + dx, y + dy)]) > SOFT_DIST}
    hole |= {(x + dx, y + dy) for x, y in mask for dx in (-1, 0, 1) for dy in (-1, 0, 1) if inside(x + dx, y + dy)}
    plain = lambda x, y: inside(x, y) and (x, y) not in hole and _dist(_px(img, x, y), bg[(x, y)]) <= TEXT_DIST
    for x, y in hole:
        c = bg[(x, y)]
        a = max(1, c[3])
        img[y][x * 4:x * 4 + 4] = bytes([min(255, round(c[k] * 255 / a)) for k in range(3)] + [round(c[3])])
    order = sorted(hole)
    for _ in range(30):
        for x, y in order:
            nb = [(x + dx, y + dy) for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))
                  if (x + dx, y + dy) in hole or plain(x + dx, y + dy)]
            if nb:
                for k in range(4):
                    img[y][x * 4 + k] = sum(img[yy][xx * 4 + k] for xx, yy in nb) // len(nb)


def _blend_rgba(img, mask, ox, oy, colour):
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
            r[o + 3] = round(r[o + 3] + (max(r[o + 3], colour[3]) - r[o + 3]) * a)


def draw(tex: pica.Texture, labels: list[dict], font: dict) -> tuple[int, int, list[bytearray]]:
    """The texture with each label redrawn, SCALE times larger, rows in memory order. A label is
    {"box", "en"} and optionally "align" (left/right), "scale" (of the size), "span" ([x0, x1]:
    the width the English may use, when wider than the box), "dist" (how far from the background
    a texel counts as text, lower for faint text), "ink" and "glow" (RGBA, for text whose
    colours are not found by themselves; "glow": null for none) and "circle" ([cx, cy, r]: only
    texels inside it are text, for the letters inside a stamp's ring)."""
    w, h = tex.width, tex.height
    top_down = getattr(tex, "top_down", False)  # layout pictures are stored top row first
    img = pica.decode(tex)
    img = img if top_down else img[::-1]  # upright
    styles = []
    for lb in labels:
        box = lb["box"]
        mask, bg = text_mask(img, w, h, box, dist=lb.get("dist", TEXT_DIST))
        if "circle" in lb:  # a stamp: keep its ring, take only what is inside it
            cx, cy, r = lb["circle"]
            mask = {(x, y) for x, y in mask if (x + 0.5 - cx) ** 2 + (y + 0.5 - cy) ** 2 < r * r}
        if len(mask) < 4:
            raise LabelError(f"no text in box {box} of texture {tex.index}")
        ink, glow = _colours(img, mask, bg)
        styles.append((tuple(lb.get("ink", ink)), (tuple(lb["glow"]) if lb["glow"] else None) if "glow" in lb else glow))
        keep = [bytearray(r) for r in img] if "circle" in lb else None
        _fill(img, w, h, mask, _region(img, w, h, box), bg)
        if keep:  # the ring stays as it was
            for y in range(h):
                for x in range(w):
                    if (x + 0.5 - cx) ** 2 + (y + 0.5 - cy) ** 2 >= r * r:
                        img[y][x * 4:x * 4 + 4] = keep[y][x * 4:x * 4 + 4]
    big = buttons._upscale(img, w, h, SCALE)
    cap = font["glyphs"]["H"]["h"] / font["em"]
    for lb, (ink, glow) in zip(labels, styles):
        x0, y0, x1, y1 = lb["box"]
        lines = lb["en"].split("\n")
        line_h = (y1 - y0) / len(lines)
        size = line_h * CAP / cap * SCALE * lb.get("scale", 1.0)
        if "span" in lb:  # text may use more width than the Japanese did (a plate's inside)
            x0, x1 = lb["span"]
        room = (x1 - x0 + 2) * SCALE
        for n, text in enumerate(lines):
            if not text:  # the Japanese only goes (its place is taken by something else)
                continue
            adv = buttons._text_width(font, text) / font["em"]
            s, squeeze = size, 1.0
            if adv * s > room:
                squeeze = max(MIN_SQUEEZE, room / (adv * s))
                if adv * s * squeeze > room:
                    s = room / (adv * squeeze)
            mw, mh, base, mask = buttons.label_mask(font, text, s, squeeze)
            width = adv * s * squeeze
            if lb.get("align") == "left":
                ox = x0 * SCALE
            elif lb.get("align") == "right":
                ox = round(x1 * SCALE - width)
            else:
                ox = round((x0 + x1) / 2 * SCALE - width / 2)
            mid = (y0 + line_h * (n + 0.5)) * SCALE
            oy = round(mid + cap * s / 2) - base
            if glow:
                _blend_rgba(big, buttons._grow(mask, SCALE + 1), ox, oy, glow)
            _blend_rgba(big, mask, ox, oy, ink)
    return w * SCALE, h * SCALE, big if top_down else big[::-1]


def load(path: Path) -> list[dict]:
    return json.loads(path.read_text(encoding="utf-8"))["textures"]


def write_pack(files: dict[str, bytes], textures: list[dict], textures_dir: Path,
               progress=lambda done, total: None) -> list[Path]:
    """Draw every {"file", "index", "src", "labels"} texture (index: number in a G1T file, or
    picture name in a layout archive) into textures_dir; LabelError when a
    texture is not the one its labels were made for."""
    font = buttons.load_font()
    textures_dir.mkdir(parents=True, exist_ok=True)
    cache, out = {}, []
    for n, t in enumerate(textures):
        progress(n, len(textures))
        if t["file"] not in files:
            raise LabelError(f"{t['file']} is not in the dump")
        if t["file"] not in cache:
            try:
                raw = files[t["file"]]
                cache[t["file"]] = (layout.textures(raw) if t["file"].endswith(".arc")
                                    else {x.index: x for x in pica.g1t_textures(raw)})
            except (ValueError, struct.error) as e:
                raise LabelError(f"{t['file']}: {e}") from e
        tex = cache[t["file"]].get(t["index"])
        if tex is None or tex.bytes_hash() != t["src"]:
            raise LabelError(f"{t['file']} texture {t['index']} is not the one the labels were made for")
        path = textures_dir / tex.pack_name()
        if path in out:  # the same picture stored twice: the game shows one drawing for both
            continue
        if path.exists():
            raise LabelError(f"{t['file']} texture {t['index']} is drawn twice")
        w, h, rows = draw(tex, t["labels"], font)
        path.write_bytes(buttons.png_rgba(w, h, rows))
        out.append(path)
    return out
