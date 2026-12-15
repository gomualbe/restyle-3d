"""Dev tool: extract Japanese strings from game message files.

Output is git-ignored game text.
"""

import argparse
import json
import sys
from pathlib import Path

repo_root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(repo_root / "tools"))

from fabstyle_tools import msg  # noqa: E402


def cells(line: str) -> int:
    """Width of a line after removing placeholders.

    A char counts 1 if ord < 0x80 or 0xFF61 <= ord <= 0xFF9F, else 2.
    """
    return sum(1 if ord(c) < 0x80 or 0xFF61 <= ord(c) <= 0xFF9F else 2
               for c in msg._PH.sub("", line))


def extract_file(path: Path) -> dict:
    """Parse a .dat file and return its Japanese strings with their line budgets."""
    strings = []
    for i, raw in enumerate(msg.parse(path.read_bytes())):
        text = msg.to_text(raw)
        if not msg.has_japanese(text):
            continue
        strings.append({
            "i": i,
            "src": msg.src_hash(raw),
            "ja": text,
            "max_cols": max(cells(l) for l in text.split("\n")),
            "max_lines": text.count("\n") + 1,
        })
    return {"file": path.name, "strings": strings}


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description="Extract Japanese strings from message files.")
    parser.add_argument("--msg-dir", type=Path, default=repo_root / "original_assets" / "romfs" / "Msg")
    parser.add_argument("--out", type=Path, default=repo_root / "work" / "ja")
    args = parser.parse_args(argv)

    if not args.msg_dir.exists():
        print(f"Error: msg-dir does not exist: {args.msg_dir}", file=sys.stderr)
        return 1

    out_msg_dir = args.out / "msg"
    out_msg_dir.mkdir(parents=True, exist_ok=True)
    dat_files = sorted(args.msg_dir.glob("*.dat"))
    total = 0
    for dat_path in dat_files:
        result = extract_file(dat_path)
        total += len(result["strings"])
        (out_msg_dir / (dat_path.stem + ".json")).write_text(
            json.dumps(result, ensure_ascii=False, indent=1), encoding="utf-8")
    print(f"{len(dat_files)} files, {total} strings")
    return 0


if __name__ == "__main__":
    sys.exit(main())
