#!/usr/bin/env python3
"""Dev tool: put the game's text in another language from the Japanese and our own English, through
an OpenAI-compatible endpoint (a local model). Answers are kept in work/<lang>/cache.json, so a run
can be stopped and started again; --write makes translations/<lang>/ from them.

    python scripts/text_localize.py --lang it --kind msg [--only msgsec101] [--limit 40]
    python scripts/text_localize.py --lang it --kind msg --write
"""
import argparse
import json
import re
import sys
import time
import urllib.request
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "tools"))
sys.path.insert(0, str(REPO / "scripts"))
from fabstyle_tools import dictionary, lang, msg, persondata  # noqa: E402
from text_translate import MODES, budget, selectors  # noqa: E402

CHOICE_COLS = 16
EVENTS = re.compile(r"msgsec(02[0-9]|03[0-9]|1\d\d)$")
BATCH = 12
TRIES = 3
ANSWER = r"^\s*(\d+)\t\s*(?:\d+x\d+[\t :]*)?(?:(?:IT|JA|EN): ?)?(.*?)\s*$"
LINKS = re.compile(r"\{1B\}(?:C.|h.{4})")
FORMAT = re.compile(r"%[-+0]*\d*(?:\.\d+)?[a-z]")


def visible(text: str) -> int:
    """Cells the text takes on screen: no codes, and letters written with two counted as two."""
    return sum(len(p) for code, p in lang.pieces(text) if not code)


# What the texts use for looks and the accents of some languages need as symbols.
_SPARE = {"[": "", "]": "", "{": "", "}": "", "~": "", "*": "", "$": "", "`": "'", ";": ",", "<": '"', ">": '"',
          "^": "", "#": "", "@": "", "|": ""}


def tidy(text: str) -> str:
    """text without the symbols the active language draws its accents over."""
    taken = set(lang.ACCENTS[lang._active].values())
    return "".join(p if n % 2 else "".join(_SPARE[c] if c in taken else c for c in p)
                   for n, p in enumerate(lang.CODES.split(text)))


def wrap(text: str, cols: int) -> str:
    """text broken again at spaces, in lines of at most cols characters (placeholders not counted)."""
    lines, cur = [], ""
    for word in re.split(r" (?![?!:;](?:\s|$|\"|\{))", text.replace("\n", " ")):  # French "mot ?" stays together
        new = f"{cur} {word}" if cur else word
        if cur and visible(new) > cols:
            lines.append(cur)
            cur = word
        else:
            cur = new
    return "\n".join(lines + [cur])


def share_boxes(strings: list[dict]) -> None:
    """In the event and quiz files, short lines that follow each other are the choices of one
    question: they share a box, so each may be as wide as the widest of them (and CHOICE_COLS)."""
    run: list[dict] = []
    for u in strings + [{"lines": 0}]:
        if u["lines"] == 1:
            run.append(u)
            continue
        widest = max([CHOICE_COLS] + [x["cols"] for x in run])
        for x in run:
            x["cols"] = widest
        run = []


def units(kind: str) -> list[dict]:
    """Every text of this kind: ja (when known), en, cols, lines, room (bytes, 0 = no limit), where."""
    out = []
    if kind == "msg":
        for p in sorted((REPO / "translations/en/msg").glob("*.json")):
            ja = {e["i"]: e for e in json.loads((REPO / "work/ja/msg" / p.name).read_text(encoding="utf-8"))["strings"]}
            here: list[dict] = []
            for s in json.loads(p.read_text(encoding="utf-8"))["strings"]:
                e, rows = ja[s["i"]], s["en"].split("\n")
                src = e["ja"]
                for m in MODES:
                    src = src.replace(m, "")
                here.append({"file": p.stem, "ja": src, "en": s["en"], "room": 0,
                            "cols": max(budget(e, True), *map(visible, rows)), "lines": max(e["max_lines"], len(rows))})
            if EVENTS.match(p.stem):
                share_boxes(here)
            out += here
        return out
    if kind == "gamedata":
        for p in sorted((REPO / "translations/en/gamedata").glob("*.json")):
            for f in json.loads(p.read_text(encoding="utf-8"))["fields"]:
                out.append({"file": p.stem, "ja": "", "en": f["en"], "cols": f["len"] - 1,
                            "lines": f["en"].count("\n") + 1, "room": f["len"] - 1})
    elif kind == "dictionary":
        for e in json.loads((REPO / "translations/en/dictionary.json").read_text(encoding="utf-8"))["entries"]:
            out.append({"file": kind, "ja": "", "en": e["en"], "cols": dictionary.MAX_COLS,
                        "lines": dictionary.MAX_LINES, "room": dictionary.ROOM - 1})
    elif kind == "persondata":
        for f in json.loads((REPO / "translations/en/persondata.json").read_text(encoding="utf-8"))["fields"]:
            room = persondata.field_len(int(f["off"], 16)) - 1
            out.append({"file": kind, "ja": "", "en": f["en"], "cols": room, "lines": 1, "room": room})
    return out


CR = "{0D}\n"  # how the longer explanations break their lines


def key(u: dict) -> str:
    return json.dumps([u["ja"], u["en"], u["cols"], u["lines"], u["room"]], ensure_ascii=False)


def fix(u: dict, text: str) -> tuple[str | None, str]:
    """(the text ready for the game, "") or (None, why not)."""
    text = text.replace("{0D}", "").replace("\\n", "\n").strip(" ").translate(str.maketrans("’‘“”„–—\u00a0\u202f", "''\"\"\"--  "))
    text = re.sub(" ?»", '"', re.sub("« ?", '"', text)).replace("…", "...")
    picture = u["file"].startswith("ui/")  # drawn with a font of its own, no symbols stand for letters
    if lang._active != "it" and not picture:
        text = tidy(text)
    if lang._active == "de":  # one way of writing dots, the one that takes less room
        text = re.sub(r"(?<=\w) \.\.\.", "...", text)
    text = re.sub(r"\n([?!:;](?:\s|$))", r" \1", text) if lang._active == "fr" else text
    if lang._active != "it":
        text = re.sub(r"(?<=\S) *\n *(?=\S)", "\n", text)
    if "\\" in text:
        return None, "a backslash: a line break is \\n"
    en = u["en"].replace("{0D}", "")
    if msg.placeholders(text) != msg.placeholders(en):
        return None, "keep every {..} code, in the same order"
    if sorted(LINKS.findall(text)) != sorted(LINKS.findall(en)):
        return None, "keep the glossary codes {1B}C.. and {1B}h.... exactly"
    if selectors(text) != selectors(en) or FORMAT.findall(text) != FORMAT.findall(en):
        return None, "keep every code and %.. exactly"
    if "\t" in text or re.search(r"^(EN|JA):|\bIT:|MAX:|^\d+x\d+", text):
        return None, "only the number and the text"
    if u["room"] and u["file"] != "dictionary" and [not r for r in text.split("\n")] != [not r for r in en.split("\n")]:
        return None, "keep the same line breaks"
    if msg.has_japanese(text):
        return None, "Japanese left in"
    try:
        if not picture:
            lang.pieces(text)
    except ValueError:
        return None, "do not use " + " ".join(lang.ACCENTS[lang._active].values())
    if not text.strip():
        return None, "empty"

    def fits(t: str) -> bool:
        rows = t.split("\n")
        return len(rows) <= u["lines"] and all((len(r) if picture else visible(r)) <= u["cols"] for r in rows)
    try:
        if not picture:
            "".join(c for code, p in lang.pieces(text) if not code for c in p if c not in en).encode("ascii")
    except ValueError:
        return None, "a character the game cannot show"
    if not fits(text):
        if u["file"] == "dictionary" and "\n" in text:  # the title keeps its own line
            title, rest = text.split("\n", 1)
            text = title + "\n" + wrap(rest, u["cols"])
        else:
            text = wrap(text, u["cols"])
        if not fits(text):
            return None, f"too long: at most {u['lines']} lines of {u['cols']} characters, say it shorter"
    if u["room"] and len(lang.narrow(text)) > u["room"]:
        return None, f"too long: at most {u['room']} characters in all"
    return (text.replace("\n", CR) if "{0D}" in u["en"] else text), ""


def ask(endpoint: str, model: str, system: str, user: str, temperature: float) -> str:
    body = json.dumps({"model": model, "temperature": temperature, "max_tokens": 4096,
                       "messages": [{"role": "system", "content": system}, {"role": "user", "content": user}]}).encode()
    req = urllib.request.Request(endpoint + "/chat/completions", data=body, headers={"Content-Type": "application/json"})
    for wait in (5, 30, 120, 0):  # the server may be restarting
        try:
            with urllib.request.urlopen(req, timeout=300) as r:
                return json.loads(r.read())["choices"][0]["message"]["content"]
        except OSError:
            if not wait:
                raise
            time.sleep(wait)
    raise AssertionError


def item(n: int, u: dict, why: str) -> str:
    flat = [t.replace("{0D}", "").replace("\n", "\\n") for t in (u["ja"], u["en"])]
    limit = f"{u['lines']}x{u['cols']}"
    return "\t".join([str(n)] + ([f"JA: {flat[0]}"] if flat[0] else []) + [f"EN: {flat[1]}", f"MAX: {limit}"]
                     + ([f"FIX: {why}"] if why else []))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--lang", required=True, choices=[c for c in lang.LANGUAGES if c != "en"])
    ap.add_argument("--kind", required=True, choices=["msg", "gamedata", "dictionary", "persondata"])
    ap.add_argument("--only")
    ap.add_argument("--limit", type=int, default=0, help="stop after this many texts")
    ap.add_argument("--write", action="store_true", help="make the translation files from the cache")
    ap.add_argument("--endpoint", default="http://127.0.0.1:1234/v1")
    ap.add_argument("--model", default="")
    a = ap.parse_args()
    lang.use(a.lang)
    work = REPO / "work" / a.lang
    work.mkdir(parents=True, exist_ok=True)
    cache_file = work / f"cache-{a.kind}.json"
    cache = json.loads(cache_file.read_text(encoding="utf-8")) if cache_file.is_file() else {}
    todo = [u for u in units(a.kind) if not a.only or u["file"] == a.only]
    if a.write:
        return write(a.lang, a.kind, todo, cache)
    model = a.model or json.loads(urllib.request.urlopen(a.endpoint + "/models", timeout=20).read())["data"][0]["id"]
    system = (REPO / "translations" / a.lang / "guide.md").read_text(encoding="utf-8")
    todo = list({key(u): u for u in todo if key(u) not in cache}.values())
    todo = todo[:a.limit] if a.limit else todo
    bad, start = [], time.time()
    for at in range(0, len(todo), BATCH):
        left = [(n, u, "") for n, u in enumerate(todo[at:at + BATCH], 1)]
        for turn in range(TRIES):
            if not left:
                break
            got = {}
            size = 4 if turn else BATCH  # a broken answer loses fewer texts
            for k in range(0, len(left), size):
                part = left[k:k + size]
                answer = ask(a.endpoint, model, system, "\n".join(item(*x) for x in part), 0.2 + 0.3 * turn)
                got |= dict(re.findall(ANSWER, answer, re.M))
            again = []
            for n, u, _why in left:
                text, why = fix(u, got[str(n)]) if str(n) in got else (None, "no answer")
                if text is None:
                    again.append((n, u, why))
                else:
                    cache[key(u)] = text
            left = again
        bad += [{"file": u["file"], "en": u["en"], "ja": u["ja"], "why": why} for _, u, why in left]
        cache_file.write_text(json.dumps(cache, ensure_ascii=False, indent=0), encoding="utf-8")
        done = min(at + BATCH, len(todo))
        print(f"{done}/{len(todo)} refused {len(bad)} {time.time() - start:.0f}s", flush=True)
    (work / f"refused-{a.kind}.json").write_text(json.dumps(bad, ensure_ascii=False, indent=1), encoding="utf-8")
    return 0


def write(code: str, kind: str, todo: list[dict], cache: dict) -> int:
    """translations/<code>/ files like the English ones; texts not in the cache are listed."""
    missing = 0
    by_place = iter(todo)

    def translated(o: dict) -> dict:
        nonlocal missing
        text = cache.get(key(next(by_place)))
        missing += text is None
        return {k: v for k, v in o.items() if k != "en"} | {code: text if text is not None else o["en"]}
    base = REPO / "translations/en"
    files = {"msg": sorted((base / "msg").glob("*.json")), "gamedata": sorted((base / "gamedata").glob("*.json")),
             "dictionary": [base / "dictionary.json"], "persondata": [base / "persondata.json"]}[kind]
    names = {u["file"] for u in todo}
    for p in files:
        if p.stem not in names:
            continue
        data = json.loads(p.read_text(encoding="utf-8"))
        part = next(k for k in ("strings", "fields", "entries") if k in data)
        data[part] = [translated(o) for o in data[part]]
        dest = REPO / "translations" / code / p.relative_to(base)
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_text(json.dumps(data, ensure_ascii=False, indent=1) + "\n", encoding="utf-8", newline="\n")
    print(f"{missing} texts still in English")
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
