"""Tests for the English labels drawn into game pictures, on a synthetic texture."""
import pytest

from fabstyle_tools import buttons, labels, pica
from test_buttons import rgba8_g1t

PANEL = (250, 235, 235, 255)
INK = (110, 70, 70, 255)
BOX = [8, 12, 40, 20]  # upright x0 y0 x1 y1


def panel_rows():
    """64x32 panel with a dark 'word' (three strokes) in BOX, transparent first column."""
    up = [[(0, 0, 0, 0) if x == 0 else PANEL for x in range(64)] for _ in range(32)]
    for y in range(BOX[1], BOX[3]):
        for x in range(BOX[0], BOX[2]):
            if (x - BOX[0]) % 10 < 4:
                up[y][x] = INK
    return up[::-1]


@pytest.fixture
def texture():
    return pica.g1t_textures(rgba8_g1t(panel_rows()))[0]


def upright(rows):
    return rows[::-1]


def test_find_lines_finds_the_word(texture):
    img = pica.decode(texture)[::-1]
    assert labels.find_lines(img, 64, 32, [2, 2, 62, 30]) == [BOX]


def test_draw_erases_text_and_writes_english_in_its_colour(texture):
    w, h, rows = labels.draw(texture, [{"box": BOX, "en": "I"}], buttons.load_font())
    assert (w, h) == (64 * labels.SCALE, 32 * labels.SCALE)
    up = upright(rows)
    px = lambda x, y: tuple(up[y][x * 4:x * 4 + 4])
    s = labels.SCALE
    # left stroke of the old word, away from the centred "I": background again
    assert all(abs(a - b) <= 8 for a, b in zip(px(9 * s, 16 * s), PANEL))
    # the "I" in the middle of the box, in the old ink
    mid = [px(x, 16 * s) for x in range(22 * s, 26 * s)]
    assert any(all(abs(a - b) <= 8 for a, b in zip(p, INK)) for p in mid)
    # outside the box nothing changes
    assert px(50 * s, 4 * s) == PANEL and px(0, 4 * s) == (0, 0, 0, 0)


def test_draw_rejects_box_without_text(texture):
    with pytest.raises(labels.LabelError, match="no text"):
        labels.draw(texture, [{"box": [44, 4, 60, 10], "en": "X"}], buttons.load_font())


def test_write_pack_checks_source_and_names(texture, tmp_path):
    raw = rgba8_g1t(panel_rows())
    t = {"file": "/UI/X.g1t", "index": 0, "src": texture.bytes_hash(), "labels": [{"box": BOX, "en": "Hi"}]}
    out = labels.write_pack({"/UI/X.g1t": raw}, [t], tmp_path)
    assert [p.name for p in out] == [texture.pack_name()]
    with pytest.raises(labels.LabelError, match="drawn twice"):
        labels.write_pack({"/UI/X.g1t": raw}, [t], tmp_path)
    with pytest.raises(labels.LabelError, match="not the one"):
        labels.write_pack({"/UI/X.g1t": raw}, [dict(t, src="00000000")], tmp_path / "b")
    with pytest.raises(labels.LabelError, match="not in the dump"):
        labels.write_pack({}, [t], tmp_path / "c")


def test_label_font_has_every_character_of_the_pictures():
    from fabstyle_tools import english
    font = buttons.load_font()
    textures = labels.load(english.default_translations() / "ui" / "labels.json")
    buttons_list = buttons.load_labels(english.default_translations() / "ui" / "buttons.json")
    assert not {(t["file"], t["index"]) for t in textures} & {(b["file"], b["index"]) for b in buttons_list}
    for t in textures:
        assert len(t["src"]) == 16 and t["labels"], t["file"]
        for lb in t["labels"]:
            text = lb["en"].replace("\n", "")
            assert text.isascii() and all(c in font["glyphs"] for c in text if c != " "), lb


def test_labels_draw_on_the_real_dump(tmp_path):
    """Every picture of labels.json is in the dump, is the one its labels were made for, and draws."""
    from pathlib import Path
    from fabstyle_tools import english
    romfs = Path(__file__).resolve().parents[2] / "original_assets" / "romfs"
    if not romfs.exists():
        pytest.skip("real dump not available")
    textures = labels.load(english.default_translations() / "ui" / "labels.json")
    files = {t["file"]: (romfs / t["file"].lstrip("/")).read_bytes() for t in textures}
    assert labels.write_pack(files, textures, tmp_path)
