"""The languages the game's text can be set up in, and the accented letters the game's font lacks.

Translation files name their text after their language ("en", "it"). load() gives it back under
"en" whatever the language, so the modules that write the game's files need not know which it is.

The game's narrow letters are plain ASCII. An accented letter is written as an ASCII symbol the
text does not use, and fontpack.py draws the letter over that symbol in the font. Which letters
those are depends on the language: use() picks it, once, before the files are written.
"""
import json
import re
from pathlib import Path

LANGUAGES = {"en": "English", "it": "Italian", "de": "German", "es": "Spanish", "fr": "French",
             "pt": "Portuguese"}
# not "\\": the game draws the yen sign there; "=" stays, the Academy's sums need it
_SYMBOLS = "`@|<>^#$*;~{}[]"
ACCENTS = {
    "en": {},
    "it": {"à": "`", "è": "@", "é": "|", "ì": "<", "ò": "^", "ù": "#"},
    **{code: dict(zip(letters, _SYMBOLS)) for code, letters in {
        "de": "äöüßÄÖÜ",
        "es": "áéíóúñü¿¡ÁÉÍÓÚÑ",
        "fr": "àâçèéêëîïôùûÀÇÉ",
        "pt": "áâãàçéêíóôõúÁÉÓ",
    }.items()},
}
# Letters with no symbol left for them, as each language writes them on plain keyboards.
PLAIN = {
    "en": {},
    "it": {"À": "A'", "È": "E'", "É": "E'", "Ì": "I'", "Ò": "O'", "Ù": "U'"},
    "de": {"é": "e", "è": "e", "à": "a"},
    "es": {"Ü": "U", "º": "o", "ª": "a"},
    "fr": {"Â": "A", "È": "E", "Ê": "E", "Ë": "E", "Î": "I", "Ï": "I", "Ô": "O", "Ù": "U", "Û": "U",
           "ü": "u", "œ": "oe", "Œ": "Oe"},
    "pt": {"À": "A", "Â": "A", "Ã": "A", "Ç": "C", "Ê": "E", "Í": "I", "Ô": "O", "Õ": "O", "Ú": "U",
           "º": "o", "ª": "a"},
}
# Codes inside a text: their characters are never letters to show.
CODES = re.compile(r"(\{1B\}C.|\{1B\}h.{4}|\{02\}(?!\{).|\{[0-9A-F]{2}(?:[0-9A-F]{2})?\})", re.S)

_active = "it"


def use(language: str) -> None:
    """Write accented letters as this language does, from now on."""
    global _active
    if language not in LANGUAGES:
        raise ValueError(f"unknown language {language!r}")
    _active = language


def load(path: Path) -> dict:
    """A translation file, its text under "en"."""
    def rename(o: dict) -> dict:
        for code in LANGUAGES:
            if code != "en" and code in o and "en" not in o:
                o["en"] = o.pop(code)
        return o
    return json.loads(path.read_text(encoding="utf-8"), object_hook=rename)


def is_accented(language: str) -> bool:
    """Whether the language needs the letters drawn in the font."""
    return bool(ACCENTS[language])


def pieces(text: str) -> list[tuple[bool, str]]:
    """text cut into (is a code, part), accented letters as the ASCII symbols that stand for them.
    ValueError when the text has an accented letter and also one of those symbols."""
    accents, plain = ACCENTS[_active], PLAIN[_active]
    parts = [(n % 2 == 1, p) for n, p in enumerate(CODES.split(text)) if p]
    letters = "".join(p for code, p in parts if not code)
    if any(c in accents or c in plain for c in letters):
        clash = [s for s in accents.values() if s in letters]
        if clash:
            raise ValueError(f"{clash[0]!r} cannot be used in a text with accented letters")
    return [(code, p if code else "".join(accents.get(c) or plain.get(c) or c for c in p)) for code, p in parts]


def narrow(text: str) -> str:
    """pieces(), joined."""
    return "".join(p for _code, p in pieces(text))
