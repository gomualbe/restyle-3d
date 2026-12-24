"""Acceptance run for the packaged release.

Usage:
    python -I scripts/acceptance.py --zip dist/FabStyle-v0.5.0-Windows-x64.zip \
        --rom "FabStyle (Japan).3ds" [--keep] [--dry-run]

Unzips the package into a temp dir whose path has spaces and non-ASCII characters, then with a
reduced PATH (Windows system directories only) runs the manifest's prepare command for Japanese
and for English (checking that an English string landed in the built message file), and runs the game in FabStyle.exe with no window on the
English data. Passes when the emulator reports more than MIN_DRAWS draws. Stdlib only.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
HEADLESS_FRAMES = 5500
MIN_DRAWS = 20000
DRAWS_RE = re.compile(r"(\d+) draws")


def build_plan(pkg: Path, rom: Path, work: Path) -> list[tuple[str, list[str]]]:
    """Return the (label, argv) steps: prepare jp, prepare en, and the game with no window on the en data."""
    py = str(pkg / "python" / "python.exe")
    program = str(pkg / "FabStyle.exe")
    jp = work / "Fab Niccolò jp"
    en = work / "Fab Niccolò en"
    build = [py, "-I", "-m", "fabstyle_tools.build", "prepare", "--rom", str(rom)]
    return [
        ("prepare jp", build + ["--data", str(jp)]),
        ("prepare en --english", build + ["--data", str(en), "--english"]),
        ("FabStyle --headless",
         [program, str(rom), "--data", str(en), "--headless", str(HEADLESS_FRAMES), "--mute"]),
    ]


def last_draws(text: str) -> int:
    """Return the draw count of the last Zakuro status line in text, or 0 when there is none."""
    matches = DRAWS_RE.findall(text)
    return int(matches[-1]) if matches else 0


def reduced_env() -> dict[str, str]:
    """Return a copy of os.environ with PATH reduced to Windows system dirs, so the packaged build must not depend on anything on the host PATH."""
    env = dict(os.environ)
    root = os.environ.get("SystemRoot", r"C:\Windows")
    env["PATH"] = f"{root}\\system32;{root}"
    return env


def english_sample(translations: Path) -> tuple[str, bytes]:
    """A plain-ASCII piece of an English string (between placeholders and line breaks) and its file."""
    for f in sorted((translations / "msg").glob("*.json")):
        d = json.loads(f.read_text(encoding="utf-8"))
        for s in d["strings"]:
            for piece in re.split(r"\{[0-9A-F]+\}|\n", s["en"]):
                if len(piece) >= 12 and piece.isascii() and piece.isprintable():
                    return d["file"], piece.encode("ascii")
    raise RuntimeError(f"no plain English string in {translations}")


def check_english(data: Path, translations: Path) -> None:
    """The English prepare wrote our text into the message file (the codec keeps ASCII as is)."""
    name, text = english_sample(translations)
    built = data / "mods" / "0004000000071D00" / "romfs" / "Msg" / name
    if not built.is_file() or text not in built.read_bytes():
        raise RuntimeError(f"{built} does not hold the English text {text.decode()!r}")
    print(f"OK: English text found in {name}")


def run_step(label: str, argv: list[str], env: dict[str, str], cwd: Path) -> str:
    print(f"== {label}", flush=True)
    res = subprocess.run(
        argv,
        cwd=str(cwd),
        env=env,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=7200,
    )
    print(res.stdout, end="", flush=True)
    if res.stderr:
        print(res.stderr, end="", file=sys.stderr, flush=True)
    if res.returncode != 0:
        raise RuntimeError(f"step {label!r} failed with exit code {res.returncode}")
    return res.stdout + res.stderr  # hand fix: Zakuro may print its status line to stderr


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Run the packaged-release acceptance pipeline.")
    parser.add_argument("--zip", type=Path, required=True, help="source zip archive")
    parser.add_argument("--rom", type=Path, required=True, help="input rom path")
    parser.add_argument("--keep", action="store_true", help="keep the temp work dir")
    parser.add_argument("--dry-run", action="store_true", help="print the plan only")
    args = parser.parse_args(argv)

    if args.dry_run:
        work = Path("<work>")
    else:
        # Steps run with the package folder as cwd, so every input path must be absolute.
        args.zip, args.rom = args.zip.resolve(), args.rom.resolve()
        work = Path(tempfile.mkdtemp(prefix="fab acc Niccolò "))

    try:
        root = work / "Prog Ünï"
        pkg = root / args.zip.stem
        plan = build_plan(pkg, args.rom, work)

        if args.dry_run:
            print(f"step 1 extract: {args.zip} -> {root}")
            for i, (label, cmd) in enumerate(plan, start=2):
                print(f"step {i} {label}: {' '.join(cmd)}")
            return 0

        try:
            zipfile.ZipFile(args.zip).extractall(pkg)
            env = reduced_env()
            out = ""
            for label, cmd in plan:
                out = run_step(label, cmd, env, pkg)
                if label.startswith("prepare en"):
                    check_english(work / "Fab Niccolò en", REPO / "translations" / "en")
            en_log = work / "Fab Niccolò en" / "zakuro.log"
            draws = last_draws(out)
            if draws == 0 and en_log.is_file():
                draws = last_draws(en_log.read_text(encoding="utf-8", errors="replace"))
            if draws <= MIN_DRAWS:
                print(f"error: Zakuro reported {draws} draws, expected more than {MIN_DRAWS}",
                      file=sys.stderr)
                return 1
            print(f"OK: {draws} draws in {HEADLESS_FRAMES} frames")
            return 0
        except (RuntimeError, OSError, subprocess.SubprocessError) as e:
            print(f"error: {e}", file=sys.stderr)
            return 1
    finally:
        if not args.dry_run and not args.keep:
            shutil.rmtree(work, ignore_errors=True)
        if args.keep and not args.dry_run:
            print(f"kept: {work}")


if __name__ == "__main__":
    # -I ignores PYTHONIOENCODING, and the Windows console code page would mangle non-ASCII paths.
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(main())
