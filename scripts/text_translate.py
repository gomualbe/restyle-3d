#!/usr/bin/env python3
"""Dev tool: translate the extracted Japanese strings to English via an OpenAI-compatible endpoint
(LM Studio). Mode codes {1B48}/{1B4B} only switch kana display, so the English drops them; every
other placeholder must be kept in order. Over-budget or broken answers are asked again, then listed
in work/rejects.json for review."""

import argparse
import json
import re
import sys
import urllib.request
from pathlib import Path

repo_root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(repo_root / "tools"))
from fabstyle_tools import msg  # noqa: E402

MODES = ("{1B48}", "{1B4B}")
BATCH = 20
TRIES = 3
# Dialog boxes (wide lines) take longer English lines than the Japanese cell count: --relax.
DIALOG_MIN_COLS = 24
DIALOG_COLS = 34  # what the box of the talks holds; a longer line breaks inside a word


def budget(entry: dict, relax: bool) -> int:
    """Characters per line allowed for entry; wide (dialog) lines get DIALOG_COLS when relaxed."""
    if relax and entry["max_cols"] >= DIALOG_MIN_COLS:
        return max(entry["max_cols"], DIALOG_COLS)
    return entry["max_cols"]


def strip_modes(text: str) -> str:
    """Remove both MODES tokens from text."""
    for m in MODES:
        text = text.replace(m, "")
    return text


def required(ja: str) -> list[str]:
    """Return msg.placeholders(ja) without MODES tokens."""
    return [p for p in msg.placeholders(ja) if p not in MODES]


def selectors(text: str) -> list[str]:
    """The character after each {02}: the game reads it to pick which value to show."""
    return re.findall(r"\{02\}(?!\{)(.)", text, re.S)


def format_args(text: str) -> list[str]:
    """printf-style %s arguments. English may drop trailing ones but never add or reorder."""
    return re.findall(r"%[a-z]+", text, re.A)


def check(entry: dict, en: str | None, relax: bool = False) -> str | None:
    """Return a reason string if *en* is invalid, else None."""
    if not isinstance(en, str):
        return "not a string"
    if msg.placeholders(en) != required(entry["ja"]):
        return "placeholders"
    if selectors(en) != selectors(entry["ja"]):
        return "placeholders"
    args, ja_args = format_args(en), format_args(entry["ja"])
    if args != ja_args[: len(args)]:
        return "placeholders"
    if msg.has_japanese(en):
        return "japanese"
    if en.count("\n") + 1 > entry["max_lines"]:
        return "too many lines"
    if any(len(msg._PH.sub("", line)) > budget(entry, relax) for line in en.split("\n")):
        return "line too long"
    try:
        msg.from_text(en)
    except msg.MsgError:
        return "not encodable"
    return None


def ask(endpoint: str, model: str, system: str, user: str) -> str:
    """POST to the chat-completions endpoint and return the assistant content."""
    body = json.dumps({
        "model": model,
        "messages": [{"role": "system", "content": system}, {"role": "user", "content": user}],
        "temperature": 0.2,
        "max_tokens": 8192,
    }).encode("utf-8")
    req = urllib.request.Request(endpoint.rstrip("/") + "/chat/completions", data=body,
                                 headers={"Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=900) as resp:
        data = json.loads(resp.read())
    return data["choices"][0]["message"]["content"]


def _json_array(text: str) -> list:
    try:
        items = json.loads(text[text.index("["):text.rindex("]") + 1])
    except (ValueError, TypeError):
        return []
    return items if isinstance(items, list) else []


def parse_answer(text: str) -> dict[int, str]:
    """Extract a JSON array from *text* and return {id: en}."""
    out = {}
    for item in _json_array(text):
        if isinstance(item, dict) and "id" in item and "en" in item:
            try:
                out[int(item["id"])] = item["en"]
            except (TypeError, ValueError):
                pass
    return out


def _glossary_lines(glossary: dict) -> list[str]:
    lines = []
    if glossary.get("rules"):
        lines.append("Glossary rules:")
        lines += [f"- {r}" for r in glossary["rules"]]
    if glossary.get("terms"):
        lines.append("Glossary terms:")
        lines += [f"{ja} = {en}" for ja, en in glossary["terms"].items()]
    return lines


def system_prompt(glossary: dict) -> str:
    """Build the system prompt for translation."""
    return "\n".join([
        "You are a translator for a Japanese fashion-shop game for Nintendo 3DS. "
        "Translate Japanese text into natural, short English. "
        "Keep every {XX} or {XXXX} placeholder exactly as-is, in the same order: each item lists "
        "them in \"keep\"; the English must contain exactly those, no more, no fewer. "
        "Keep \\n line breaks. "
        "Respect each item's max_cols (characters per line, placeholders not counted) and max_lines. "
        "Use ASCII only. "
        "Answer ONLY a JSON array of {\"id\": int, \"en\": str}.",
        *_glossary_lines(glossary),
    ])


def _write(out: Path, file_name: str, strings: list) -> None:
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps({"file": file_name, "strings": sorted(strings, key=lambda s: s["i"])},
                              ensure_ascii=False, indent=1), encoding="utf-8")


def translate_file(ja_path: Path, en_dir: Path, glossary: dict, endpoint: str, model: str,
                   rejects: list, relax: bool = False) -> int:
    """Translate a single ja file. Returns number of new translations."""
    ja_data = json.loads(ja_path.read_text(encoding="utf-8"))
    out = en_dir / "msg" / ja_path.name
    existing = (json.loads(out.read_text(encoding="utf-8")) if out.exists()
                else {"file": ja_data["file"], "strings": []})
    ja_keys = {(e["i"], e["src"]) for e in ja_data["strings"]}
    results = [s for s in existing["strings"] if (s["i"], s["src"]) in ja_keys]
    done = {(s["i"], s["src"]) for s in results}
    todo = [e for e in ja_data["strings"] if (e["i"], e["src"]) not in done]
    new_count = 0
    sys_prompt = system_prompt(glossary)

    for start in range(0, len(todo), BATCH):
        pending = todo[start:start + BATCH]
        last_en: dict = {}
        last_why: dict = {}
        for _ in range(TRIES):
            if not pending:
                break
            user = json.dumps([{"id": e["i"], "text": strip_modes(e["ja"]),
                                "max_cols": budget(e, relax), "max_lines": e["max_lines"],
                                "keep": required(e["ja"])} for e in pending], ensure_ascii=False)
            answers = parse_answer(ask(endpoint, model, sys_prompt, user))
            next_pending = []
            for e in pending:
                en = answers.get(e["i"])
                why = check(e, en, relax)
                last_en[e["i"]], last_why[e["i"]] = en, why
                if why is None:
                    results.append({"i": e["i"], "src": e["src"], "en": en})
                    new_count += 1
                else:
                    next_pending.append(e)
            pending = next_pending
        for e in pending:
            rejects.append({"file": ja_data["file"], "i": e["i"], "src": e["src"], "ja": e["ja"],
                            "en": last_en.get(e["i"]), "why": last_why.get(e["i"], "unknown")})
        _write(out, ja_data["file"], results)
    return new_count


def run_check(en_dir: Path, ja_dir: Path, glossary: dict, endpoint: str, model: str) -> list:
    """Ask for a glossary and consistency review; returns suggestions, applies nothing."""
    sys_prompt = "\n".join([
        "You are a reviewer for a Japanese fashion-shop game translation. "
        "Review each translation against the glossary and for consistency. "
        "Answer ONLY a JSON array of {\"id\": int, \"suggestion\": str, \"why\": str} "
        "for items that need a change (empty array if none).",
        *_glossary_lines(glossary),
    ])
    results = []
    for en_file in sorted((en_dir / "msg").glob("*.json")):
        ja_file = ja_dir / "msg" / en_file.name
        if not ja_file.exists():
            continue
        ja_lookup = {e["i"]: e for e in json.loads(ja_file.read_text(encoding="utf-8"))["strings"]}
        en_lookup = {s["i"]: s["en"] for s in json.loads(en_file.read_text(encoding="utf-8"))["strings"]}
        pairs = [{"id": i, "ja": ja_lookup[i]["ja"], "en": en} for i, en in en_lookup.items() if i in ja_lookup]
        for start in range(0, len(pairs), BATCH):
            user = json.dumps(pairs[start:start + BATCH], ensure_ascii=False)
            for item in _json_array(ask(endpoint, model, sys_prompt, user)):
                if isinstance(item, dict) and {"id", "suggestion", "why"} <= item.keys():
                    results.append({"file": en_file.name, "i": item["id"],
                                    "en": en_lookup.get(item["id"], ""),
                                    "suggestion": item["suggestion"], "why": item["why"]})
    return results


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description="Translate Japanese game strings to English")
    parser.add_argument("--ja", type=Path, default=repo_root / "work" / "ja")
    parser.add_argument("--out", type=Path, default=repo_root / "translations" / "en")
    parser.add_argument("--only", default=None, help="only the file with this stem")
    parser.add_argument("--endpoint", default="http://localhost:1234/v1")
    parser.add_argument("--model", default="qwen4-35b-a3b")
    parser.add_argument("--check", action="store_true", help="review instead of translating")
    parser.add_argument("--work", type=Path, default=repo_root / "work")
    parser.add_argument("--relax", action="store_true",
                        help=f"allow {DIALOG_COLS} characters on lines of {DIALOG_MIN_COLS}+ cells (dialog)")
    args = parser.parse_args(argv)

    glossary_path = args.out / "glossary.json"
    glossary = (json.loads(glossary_path.read_text(encoding="utf-8")) if glossary_path.exists()
                else {"terms": {}, "rules": []})
    args.work.mkdir(parents=True, exist_ok=True)

    if args.check:
        results = run_check(args.out, args.ja, glossary, args.endpoint, args.model)
        (args.work / "check.json").write_text(json.dumps(results, ensure_ascii=False, indent=1),
                                              encoding="utf-8")
        print(f"Check complete: {len(results)} suggestions")
        return 0

    ja_msg_dir = args.ja / "msg"
    if not ja_msg_dir.exists():
        print(f"Error: {ja_msg_dir} does not exist", file=sys.stderr)
        return 1
    ja_files = [f for f in sorted(ja_msg_dir.glob("*.json")) if not args.only or f.stem == args.only]
    rejects: list = []
    total_new = 0
    for ja_path in ja_files:
        n = translate_file(ja_path, args.out, glossary, args.endpoint, args.model, rejects, args.relax)
        total_new += n
        print(f"{ja_path.stem}: {n} new")
    (args.work / "rejects.json").write_text(json.dumps(rejects, ensure_ascii=False, indent=1),
                                            encoding="utf-8")
    print(f"Total: {total_new} new translations, {len(rejects)} rejects")
    return 0


if __name__ == "__main__":
    sys.exit(main())
