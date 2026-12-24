#!/usr/bin/env python3
"""Dev tool: the game's English as numbered sheets for a translator (a person or an AI agent), and the
translated sheets back into translations/<lang>/.

    python scripts/text_sheets.py make              work/sheets/NN.txt, the same for every language
    python scripts/text_sheets.py check de 07       says which lines of work/de/out/07.txt do not fit
    python scripts/text_sheets.py fill de             asks the local model for the lines still missing
    python scripts/text_sheets.py write de          makes translations/de/ from all of work/de/out

A sheet line is  number|LINESxCOLUMNS|English ; a translated line is  number|text . Later lines win,
so a correction is added at the end. {05} tails are left out and put back; a glossary link reads
[[n:words]].
"""
import json
import re
import sys
import time
import urllib.request
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "scripts"))
import text_localize as tl  # noqa: E402
from fabstyle_tools import lang  # noqa: E402

SHEETS = REPO / "work" / "sheets"
SHEET_CHARS = 16000
TAIL = re.compile(r"(?:\{05\})+$")
LINK = re.compile(r"\{1B\}C(.)(.*?)\{1B\}C(.)\{1B\}h(.{4})", re.S)
SHORT = re.compile(r"\[\[(\d):(.*?)\]\]", re.S)
MONTHS = {"de": "Jan Feb Mär Apr Mai Jun Jul Aug Sep Okt Nov Dez", "es": "Ene Feb Mar Abr May Jun Jul Ago Sep Oct Nov Dic",
          "fr": "Jan Fév Mar Avr Mai Jui Jul Aoû Sep Oct Nov Déc", "pt": "Jan Fev Mar Abr Mai Jun Jul Ago Set Out Nov Dez"}
UI = ("ui/buttons.json", "ui/labels.json", "code.json")


def english(node) -> list[str]:
    """Every "en" string of a JSON tree, in order."""
    if isinstance(node, dict):
        return [s for k, v in node.items() for s in ([v] if k == "en" else english(v))]
    return [s for v in node for s in english(v)] if isinstance(node, list) else []


def cues(srt: str) -> list[tuple[str, str]]:
    """(number and time, words) of each subtitle."""
    blocks = [b.split("\n", 2) for b in srt.strip().split("\n\n")]
    return [(f"{number}\n{time}", words) for number, time, words in blocks]


def small_units() -> list[dict]:
    """Pictures, the program's strings and the subtitles: the Italian shows how wide they may be."""
    out = []
    for name in UI:
        texts = [json.loads((REPO / "translations" / c / name).read_text(encoding="utf-8").replace('"it":', '"en":'))
                 for c in ("en", "it")]
        for en, it in zip(*map(english, texts)):
            rows = max(en.count("\n"), it.count("\n")) + 1
            cols = max(len(r) for t in (en, it) for r in t.split("\n"))
            out.append({"file": name, "ja": "", "en": en, "lines": rows, "cols": cols + 1, "room": 0})
    for p in sorted((REPO / "translations/en/subtitles").glob("*.srt")):
        for _at, words in cues(p.read_text(encoding="utf-8")):
            out.append({"file": "subtitles", "ja": "", "en": words, "lines": 2, "cols": max(48, len(words)), "room": 0})
    return out


def every_unit() -> list[dict]:
    lang.use("en")
    small = small_units() + [u for k in ("persondata", "gamedata", "dictionary") for u in tl.units(k)]
    return list({tl.key(u): u for u in small + tl.units("msg") if TAIL.sub("", u["en"]).strip()}.values())


def short(en: str) -> str:
    n = 0

    def link(m) -> str:
        nonlocal n
        n += 1
        return f"[[{n}:{m[2]}]]"
    return LINK.sub(link, TAIL.sub("", en).replace("{0D}", "")).replace("\n", "\\n")


def numbered(en: str, text: str) -> str:
    """short() of a translation: its links keep the numbers they have in the English."""
    terms = [m[3] for m in LINK.findall(en)]

    def link(m) -> str:
        at = terms.index(m[4])
        terms[at] = ""
        return f"[[{at + 1}:{m[2]}]]"
    return LINK.sub(link, TAIL.sub("", text).replace("{0D}", "")).replace("\n", "\\n")


def full(en: str, text: str) -> str:
    links = LINK.findall(en)

    def link(m) -> str:
        a, _words, b, term = links[int(m[1]) - 1]
        return f"{{1B}}C{a}{m[2]}{{1B}}C{b}{{1B}}h{term}"
    tail = TAIL.search(en)
    return SHORT.sub(link, TAIL.sub("", text.strip(" "))) + (tail.group() if tail else "")


def make() -> None:
    SHEETS.mkdir(parents=True, exist_ok=True)
    units = every_unit()
    sheets, size, last = [[]], 0, None
    for n, u in enumerate(units):
        if size > SHEET_CHARS or (last and last.startswith("msg") != u["file"].startswith("msg")):
            sheets.append([])
            size, last = 0, None
        if u["file"] != last:
            last = u["file"]
            sheets[-1].append(f"# {last}")
        sheets[-1].append(f"{n}|{u['lines']}x{u['cols']}|{short(u['en'])}")
        size += len(u["en"])
    for k, lines in enumerate(sheets):
        (SHEETS / f"{k:02}.txt").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    (SHEETS / "units.json").write_text(json.dumps(units, ensure_ascii=False), encoding="utf-8")
    print(len(units), "texts in", len(sheets), "sheets")


def read(code: str, sheet: str, units: list[dict]) -> tuple[dict[int, str], list[str]]:
    """({text number: text for the game}, what is wrong) of one translated sheet."""
    asked = [int(x) for x in re.findall(r"^(\d+)\|", (SHEETS / f"{sheet}.txt").read_text(encoding="utf-8"), re.M)]
    path = REPO / "work" / code / "out" / f"{sheet}.txt"
    got = dict(re.findall(r"^(\d+)\|(.*)$", path.read_text(encoding="utf-8"), re.M)) if path.is_file() else {}
    good, bad = {}, []
    for n in asked:
        u = units[n]
        if u["file"].startswith("ui/"):  # drawn narrower when it needs to be
            u = u | {"cols": (u["cols"] - 1) * 14 // 10 + 4}
        elif u["file"] == "code.json":
            u = u | {"cols": u["cols"] + 2}
        if str(n) not in got:
            bad.append(f"{n}: missing")
            continue
        try:
            text, why = tl.fix(u, full(u["en"], got[str(n)].replace("\\n", "\n")))
        except IndexError:
            text, why = None, "a [[n:..]] link that is not in the English"
        if text is None:
            bad.append(f"{n}: {why}\n   EN {short(u['en'])}\n   YOU {got[str(n)]}")
        else:
            good[n] = text
    return good, bad


def italian(units: list[dict]) -> dict[int, str]:
    """The corrected Italian of the messages: a second hint, close to the other Latin languages."""
    known = {}
    for p in sorted((REPO / "translations/en/msg").glob("*.json")):
        pair = [json.loads((REPO / "translations" / c / "msg" / p.name).read_text(encoding="utf-8"))["strings"] for c in ("en", "it")]
        words = {e["i"]: e["it"] for e in pair[1]}
        known |= {(p.stem, e["en"]): words[e["i"]] for e in pair[0]}
    return {n: known[u["file"], u["en"]] for n, u in enumerate(units) if (u["file"], u["en"]) in known}


def fill(code: str, endpoint: str = "http://127.0.0.1:1234/v1", size: int = 12) -> None:
    """The local model translates what is missing or does not fit, with the lines before as examples."""
    units = json.loads((SHEETS / "units.json").read_text(encoding="utf-8"))
    model = json.loads(urllib.request.urlopen(endpoint + "/models", timeout=20).read())["data"][0]["id"]
    guide = (REPO / "translations" / code / "guide.md").read_text(encoding="utf-8")
    listed = (REPO / "work" / code / "terms.txt").read_text(encoding="utf-8").splitlines()
    terms = [t.split(" = ", 1) for t in listed if len(t.split(" = ", 1)[0]) > 3]
    hints = italian(units)
    guide += ("\n\nEach line gives the English and, after IT:, a checked Italian version of the same line. "
              "Use the Italian to get the meaning and the tone right; when they differ, follow the English. "
              "Answer only number|translation, never the Italian.")
    start = time.time()
    for p in sorted(SHEETS.glob("[0-9]*.txt")):
        good, _bad = read(code, p.stem, units)
        asked = [int(x) for x in re.findall(r"^(\d+)\|", p.read_text(encoding="utf-8"), re.M)]
        todo = [n for n in asked if n not in good]
        out = REPO / "work" / code / "out" / p.name
        for at in range(0, len(todo), size):
            left = {n: "" for n in todo[at:at + size]}
            for turn in range(4):
                if not left:
                    break
                before = [n for n in asked if n in good and n < min(left)][-8:]
                english = " ".join(units[n]["en"] for n in left)
                used = [f"{a} = {b}" for a, b in terms if re.search(rf"\b{re.escape(a)}\b", english)]
                system = guide + ("\nWords already used in this game:\n" + "\n".join(used) if used else "")
                if before:
                    system += "\n\nLines already translated, for tone and context:\n" + "\n".join(
                        f"{short(units[n]['en'])} => {short(good[n])}" for n in before)
                rows = [f"{n}|{units[n]['lines']}x{units[n]['cols']}|{short(units[n]['en'])}"
                        + (f"   IT: {short(hints[n])}" if n in hints else "")
                        + (f"   (your last answer was refused: {why})" if why else "") for n, why in left.items()]
                answer = tl.ask(endpoint, model, system, "\n".join(rows), 0.2 + 0.2 * turn)
                got = {int(a): re.sub(r"^\d+x\d+\|", "", b.strip()) for a, b in re.findall(r"^(\d+)\|(.*)$", answer, re.M)}
                for n in list(left):
                    text, why = tl.fix(units[n], full(units[n]["en"], got[n].replace("\\n", "\n"))) \
                        if n in got and max(map(int, re.findall(r"\[\[(\d):", got[n])), default=0) \
                        <= len(LINK.findall(units[n]["en"])) else (None, "no answer")
                    if text is None:
                        left[n] = why
                        continue
                    good[n] = text
                    del left[n]
                    with out.open("a", encoding="utf-8", newline="\n") as f:
                        f.write(f"{n}|{numbered(units[n]['en'], text)}\n")
            for n, why in left.items():
                print(f"{code} {p.stem} {n}: {why} | {short(units[n]['en'])}")
        if todo:
            print(f"{code} sheet {p.stem}: {len(todo)} asked, {time.time() - start:.0f}s", flush=True)


def write(code: str) -> int:
    units = json.loads((SHEETS / "units.json").read_text(encoding="utf-8"))
    texts, bad = {}, []
    for p in sorted(SHEETS.glob("[0-9]*.txt")):
        good, wrong = read(code, p.stem, units)
        texts |= good
        bad += [f"{p.stem} {w}" for w in wrong]
    print("\n".join(bad[:40]), f"\n{len(bad)} texts not usable")
    cache = {tl.key(units[n]): t for n, t in texts.items()}
    same = {(units[n]["ja"], units[n]["en"]): t for n, t in texts.items()}  # the text in a box of another size
    for u in tl.units("msg"):
        if tl.key(u) not in cache and (u["ja"], u["en"]) in same:
            cache[tl.key(u)] = tl.fix(u, same[u["ja"], u["en"]])[0]
    lang.use("en")
    for kind in ("persondata", "gamedata", "dictionary", "msg"):
        tl.write(code, kind, tl.units(kind), cache)
    small = iter(small_units())

    def put(node):
        if isinstance(node, dict):
            return {code if k == "en" else k: cache.get(tl.key(next(small)), v) if k == "en" else put(v)
                    for k, v in node.items()}
        return [put(v) for v in node] if isinstance(node, list) else node
    base, dest = REPO / "translations/en", REPO / "translations" / code
    for name in UI:
        data = put(json.loads((base / name).read_text(encoding="utf-8")))
        data["comment"] = data["comment"].replace("English", lang.LANGUAGES[code])
        (dest / name).parent.mkdir(parents=True, exist_ok=True)
        (dest / name).write_text(json.dumps(data, ensure_ascii=False, indent=1) + "\n", encoding="utf-8", newline="\n")
    months = json.loads((base / "ui/months.json").read_text(encoding="utf-8"))
    months["names"] = MONTHS[code].split()
    (dest / "ui/months.json").write_text(json.dumps(months, ensure_ascii=False, indent=1) + "\n", encoding="utf-8",
                                         newline="\n")
    (dest / "subtitles").mkdir(exist_ok=True)
    for p in sorted((base / "subtitles").glob("*.srt")):
        blocks = [f"{at}\n{cache.get(tl.key(next(small)), words)}" for at, words in cues(p.read_text(encoding="utf-8"))]
        (dest / "subtitles" / p.name).write_text("\n\n".join(blocks) + "\n", encoding="utf-8", newline="\n")
    return 1 if bad else 0


def main() -> int:
    what, *rest = sys.argv[1:] or ["help"]
    if what == "make":
        make()
    elif what == "check" and len(rest) >= 2:
        lang.use(rest[0])
        units = json.loads((SHEETS / "units.json").read_text(encoding="utf-8"))
        for sheet in rest[1:]:
            good, bad = read(rest[0], sheet, units)
            print(f"sheet {sheet}: {len(good)} fine, {len(bad)} to correct")
            print("\n".join(bad))
    elif what == "fill" and rest:
        lang.use(rest[0])
        fill(rest[0])
    elif what == "write" and rest:
        lang.use(rest[0])
        return write(rest[0])
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main())
