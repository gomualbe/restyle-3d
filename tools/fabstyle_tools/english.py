"""English game files from the player's own dump: messages, character names and a sharper font.

Everything goes to <mods>/0004000000071D00/: the message files and persondata.bin under romfs/,
the font pack under textures/. The folder is emptied first; on any error it is removed again,
so the game is never left half English.
"""
import json
import shutil
from pathlib import Path

from . import fontpack, msg, ncsd, persondata, romfs

TITLE = "0004000000071D00"
PERSONDATA = "/GameData/persondata.bin"


class EnglishError(ValueError):
    """The dump does not match the translation (another revision, or modified)."""


def default_translations() -> Path:
    """translations/en shipped inside the package, or the repository's own in a dev run."""
    here = Path(__file__).resolve().parent
    packaged = here / "translations" / "en"
    return packaged if packaged.is_dir() else here.parents[1] / "translations" / "en"


def read_romfs(rom: Path, paths: set[str]) -> dict[str, bytes]:
    """The listed RomFS files of a decrypted dump, read in one pass."""
    found = {}
    with open(rom, "rb") as f:
        ncch = ncsd.open_ncch(f)
        for name, off, size in list(romfs.iter_files(f, ncch.romfs_offset)):
            if name in paths:
                f.seek(off)
                found[name] = f.read(size)
    missing = sorted(paths - found.keys())
    if missing:
        raise EnglishError(f"{missing[0]} is not in the dump")
    return found


def english_msg(name: str, raw: bytes, strings: list[dict]) -> bytes:
    """One message file with its translated strings."""
    parts = msg.parse(raw)
    for s in strings:
        i = s["i"]
        if i >= len(parts) or msg.src_hash(parts[i]) != s["src"]:
            raise EnglishError(f"{name} string {i} differs from the text it was translated from")
        try:
            parts[i] = msg.from_text(s["en"])
        except msg.MsgError as e:
            raise EnglishError(f"{name} string {i}: {e}") from e
    return msg.build(parts)


def build(rom: Path, translations: Path, mods: Path, emit=lambda fraction, message: None) -> None:
    """Write the English files for this dump into mods/TITLE; EnglishError when they do not fit."""
    msgs = [json.loads(p.read_text(encoding="utf-8"))
            for p in sorted((translations / "msg").glob("*.json"))]
    people = json.loads((translations / "persondata.json").read_text(encoding="utf-8"))
    if not msgs:
        raise EnglishError(f"no translations in {translations / 'msg'}")
    title = mods / TITLE
    shutil.rmtree(title, ignore_errors=True)
    try:
        emit(0.0, "reading your dump")
        files = read_romfs(rom, {f"/Msg/{m['file']}" for m in msgs} | {PERSONDATA, fontpack.FONT_PATH})
        out = title / "romfs"
        for n, m in enumerate(msgs):
            emit(0.1 + 0.6 * n / len(msgs), f"translating {m['file']}")
            dest = out / "Msg" / m["file"]
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(english_msg(m["file"], files[f"/Msg/{m['file']}"], m["strings"]))
        emit(0.7, "character names")
        try:
            names = persondata.apply(files[PERSONDATA], people["fields"])
        except persondata.PersonError as e:
            raise EnglishError(f"persondata.bin: {e}") from e
        (out / "GameData").mkdir(parents=True, exist_ok=True)
        (out / "GameData" / "persondata.bin").write_bytes(names)
        emit(0.8, "sharpening the font")
        fontpack.write_pack(files[fontpack.FONT_PATH], title / "textures")
    except BaseException:
        shutil.rmtree(title, ignore_errors=True)
        raise
    emit(1.0, "English ready")
