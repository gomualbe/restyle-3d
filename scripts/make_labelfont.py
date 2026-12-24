"""Make tools/fabstyle_tools/labelfont.json: printable ASCII and the accented letters of the languages from M+ Rounded 1c Medium (SIL OFL),
drawn at a large size, for the English button labels the prepare step draws.

Developer tool (needs Pillow); the player's prepare step only reads the JSON.
Run: python scripts/make_labelfont.py
"""
import base64
import json
import zlib
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

REPO = Path(__file__).resolve().parents[1]
TTF = REPO / "third_party" / "mplus-rounded" / "MPLUSRounded1c-Medium.ttf"
OUT = REPO / "tools" / "fabstyle_tools" / "labelfont.json"
EM = 96
ATLAS_W = 1024


def main() -> None:
    font = ImageFont.truetype(str(TTF), EM)
    ascent, descent = font.getmetrics()
    glyphs, placed = {}, []
    x = y = row_h = 0
    for ch in [chr(c) for c in range(32, 127)] + list("àèéìòùÀÈÉÌÒÙ°" + "äöüßÄÖÜ" + "áíóúñ¿¡ÁÍÓÚÑ" + "âçêëîïôûœÂÇÊËÎÏÔÛŒ" + "ãõÃÕªº"):
        x0, y0, x1, y1 = font.getbbox(ch, anchor="ls")
        w, h = max(0, x1 - x0), max(0, y1 - y0)
        if x + w + 2 > ATLAS_W:
            x, y, row_h = 0, y + row_h + 2, 0
        glyphs[ch] = {"x": x, "y": y, "w": w, "h": h, "left": x0, "top": y0,
                      "advance": round(font.getlength(ch), 2)}
        placed.append((ch, x, y, x0, y0))
        x += w + 2
        row_h = max(row_h, h)
    atlas = Image.new("L", (ATLAS_W, y + row_h))
    draw = ImageDraw.Draw(atlas)
    for ch, gx, gy, x0, y0 in placed:
        draw.text((gx - x0, gy - y0), ch, fill=255, font=font, anchor="ls")
    OUT.write_text(json.dumps({
        "source": "M+ Rounded 1c Medium, SIL Open Font License 1.1 (fonts/OFL.txt)",
        "em": EM, "ascent": ascent, "descent": descent,
        "width": atlas.width, "height": atlas.height,
        "alpha": base64.b64encode(zlib.compress(atlas.tobytes(), 9)).decode("ascii"),
        "glyphs": glyphs,
    }, indent=1) + "\n", encoding="utf-8", newline="\n")
    print(OUT, atlas.size)


if __name__ == "__main__":
    main()
