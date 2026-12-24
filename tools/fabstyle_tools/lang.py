"""The languages the game's text can be set up in, and the accented letters the game's font lacks.

Translation files name their text after their language ("en", "it"). load() gives it back under
"en" whatever the language, so the modules that write the game's files need not know which it is.

The game's narrow letters are plain ASCII. An accented letter is written as an ASCII symbol the
text does not use, and fontpack.py draws the letter over that symbol in the font.
"""
import json
from pathlib import Path

LANGUAGES = {"en": "English", "it": "Italian"}
# not "\\": the game draws the yen sign there
ACCENTS = {"à": "`", "è": "@", "é": "|", "ì": "<", "ò": "^", "ù": "#"}
# no room over a capital in the font: the apostrophe, as Italian does on plain keyboards
CAPITALS = {"À": "A'", "È": "E'", "É": "E'", "Ì": "I'", "Ò": "O'", "Ù": "U'"}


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
    return language != "en"


def narrow(text: str) -> str:
    """text with its accented letters as the ASCII symbols that stand for them. ValueError when
    the text has an accented letter and also one of those symbols."""
    used = [c for c in ACCENTS if c in text]
    if not used and not any(c in text for c in CAPITALS):
        return text
    clash = [s for s in ACCENTS.values() if s in text]
    if clash:
        raise ValueError(f"{clash[0]!r} cannot be used in a text with accented letters")
    return "".join(ACCENTS.get(c) or CAPITALS.get(c) or c for c in text)
