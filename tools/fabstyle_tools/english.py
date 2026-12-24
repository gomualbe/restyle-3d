"""Translated game files from the player's own dump: messages, character names and a sharper font.

The language is one of lang.LANGUAGES; English came first, hence the name of the module.

Everything goes to <mods>/0004000000071D00/: the message files and persondata.bin under romfs/,
the font pack under textures/. The folder is emptied first; on any error it is removed again,
so the game is never left half translated.
"""
import shutil
from pathlib import Path

from . import buttons, codetext, dictionary, extract, fontpack, labels as picture_labels, lang, months, msg, ncsd, persondata, romfs, tables

TITLE = "0004000000071D00"
PERSONDATA = "/GameData/persondata.bin"


class EnglishError(ValueError):
    """The dump does not match the translation (another revision, or modified)."""


def default_translations(language: str = "en") -> Path:
    """translations/<language> shipped inside the package, or the repository's own in a dev run."""
    here = Path(__file__).resolve().parent
    packaged = here / "translations" / language
    return packaged if packaged.is_dir() else here.parents[1] / "translations" / language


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


def read_code(rom: Path) -> bytes:
    """The program (ExeFS .code) of a decrypted dump, decompressed."""
    with open(rom, "rb") as f:
        return extract._exefs_code(f, ncsd.open_ncch(f))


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


def build(rom: Path, translations: Path, mods: Path, emit=lambda fraction, message: None,
          language: str = "en") -> None:
    """Write the files in this language for this dump into mods/TITLE; EnglishError when they do not fit."""
    lang.use(language)
    msgs = [lang.load(p)
            for p in sorted((translations / "msg").glob("*.json"))]
    people = lang.load(translations / "persondata.json")
    button_list = translations / "ui" / "buttons.json"
    labels = buttons.load_labels(button_list) if button_list.is_file() else []
    label_list = translations / "ui" / "labels.json"
    pictures = picture_labels.load(label_list) if label_list.is_file() else []
    glossary_file = translations / "dictionary.json"
    data_tables = [lang.load(p)
                   for p in sorted((translations / "gamedata").glob("*.json"))]
    code_file = translations / "code.json"
    code_fields = lang.load(code_file)["fields"] if code_file.is_file() else []
    terms = lang.load(glossary_file)["entries"] if glossary_file.is_file() else []
    month_file = translations / months.FILE
    try:
        month_names = months.load(month_file) if month_file.is_file() else []
    except (months.MonthError, KeyError, ValueError) as e:
        raise EnglishError(f"month names: {e}") from e
    if not msgs:
        raise EnglishError(f"no translations in {translations / 'msg'}")
    title = mods / TITLE
    shutil.rmtree(title, ignore_errors=True)
    try:
        emit(0.0, "reading your dump")
        files = read_romfs(rom, {f"/Msg/{m['file']}" for m in msgs} | {PERSONDATA, fontpack.FONT_PATH}
                           | {lb["file"] for lb in labels} | {t["file"] for t in pictures} | ({dictionary.PATH, dictionary.INDEX_PATH} if terms else set())
                           | {f"/GameData/{t['file']}" for t in data_tables}
                           | ({months.DATE_WINDOW, months.START_MONTH} if month_names else set()))
        out = title / "romfs"
        for n, m in enumerate(msgs):
            emit(0.1 + 0.6 * n / len(msgs), f"translating {m['file']}")
            dest = out / "Msg" / m["file"]
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(english_msg(m["file"], files[f"/Msg/{m['file']}"], m["strings"]))
        emit(0.7, "character names")
        try:
            names = persondata.apply(files[PERSONDATA], people["fields"])
            names = persondata.rerank(names, [f for f in people["fields"] if persondata.field_len(int(f["off"], 16)) == persondata.NAME_LEN])
        except persondata.PersonError as e:
            raise EnglishError(f"persondata.bin: {e}") from e
        (out / "GameData").mkdir(parents=True, exist_ok=True)
        (out / "GameData" / "persondata.bin").write_bytes(names)
        if terms:
            try:
                glossary = dictionary.apply(files[dictionary.PATH], terms)
            except dictionary.DictionaryError as e:
                raise EnglishError(f"dictionarystrdata.bin: {e}") from e
            (out / "GameData" / "dictionarystrdata.bin").write_bytes(glossary)
            (out / "GameData" / "dictionarydata.bin").write_bytes(dictionary.order(files[dictionary.INDEX_PATH], terms))
        for t in data_tables:
            try:
                table = tables.apply(files[f"/GameData/{t['file']}"], t["fields"])
            except tables.TableError as e:
                raise EnglishError(f"{t['file']}: {e}") from e
            (out / "GameData" / t["file"]).write_bytes(table)
        if code_fields or month_names:
            try:
                code = read_code(rom)
                extra = months.code_changes(code) if month_names else []
                (title / "exefs").mkdir(parents=True, exist_ok=True)
                (title / codetext.FILE).write_bytes(codetext.pack(code, code_fields, extra=extra))
            except (tables.TableError, months.MonthError) as e:
                raise EnglishError(f"code.bin: {e}") from e
        subtitles = sorted((translations / "subtitles").glob("*.srt"))
        if subtitles:
            # the movies' and voiced scenes' lines, the Zakuro we ship shows them over the game
            (title / "subtitles").mkdir(parents=True, exist_ok=True)
            for srt in subtitles:
                shutil.copyfile(srt, title / "subtitles" / srt.name)
        if month_names:
            try:  # the names where the game shows month numbers
                months.write(files, month_names, out, title / "textures")
            except months.MonthError as e:
                raise EnglishError(f"month names: {e}") from e
        emit(0.75, "sharpening the font")
        if lang.is_accented(language):
            try:
                font = fontpack.accented(files[fontpack.FONT_PATH], language)
            except ValueError as e:
                raise EnglishError(f"font.g1t: {e}") from e
            (out / "UI").mkdir(parents=True, exist_ok=True)
            (out / "UI" / "font.g1t").write_bytes(font)
            fontpack.write_pack(font, title / "textures", accents=True)
        else:
            fontpack.write_pack(files[fontpack.FONT_PATH], title / "textures")
        try:
            buttons.write_pack(files, labels, title / "textures",
                               lambda done, total: emit(0.8 + 0.1 * done / total, "drawing the buttons"))
        except buttons.ButtonError as e:
            raise EnglishError(f"buttons: {e}") from e
        try:
            picture_labels.write_pack(files, pictures, title / "textures",
                                      lambda done, total: emit(0.9 + 0.1 * done / total, "drawing the labels"))
        except picture_labels.LabelError as e:
            raise EnglishError(f"labels: {e}") from e
    except BaseException:
        shutil.rmtree(title, ignore_errors=True)
        raise
    emit(1.0, f"{lang.LANGUAGES[language]} ready")
