"""Acceptance run for the packaged release (Plan 2 Task 10).

Usage:
    python -I scripts/acceptance.py --zip dist/FabStyle-0.1.0-preview-windows-x64.zip \
        --rom "FabStyle (Japan).3ds" [--patch DIR] [--keep] [--dry-run]

Unzips the package into a temp dir whose path has spaces and non-ASCII characters, then with
a reduced PATH (Windows system directories only): imports the dump, installs the English patch,
builds the en variant with the packaged python and toolchain, and runs the game headless.
Prints the M1 line on success. Stdlib only.
"""
from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
DEFAULT_PATCH = REPO / "mods" / "0004000000071D00"
M1_LINE = "SVC 0x21 at 0x00104B30 r0=0FFFFFE8 r1=00000000 r2=00000000 r3=00000000"


def build_plan(pkg: Path, rom: Path, patch: Path, data: Path) -> list[tuple[str, list[str]]]:
    """Return the four (label, argv) steps for importing, patching, building and running the game."""
    py = str(pkg / "python" / "python.exe")
    sdk = str(pkg / "sdk")
    tc = str(pkg / "toolchain")
    d = str(data)

    return [
        (
            "import",
            [py, "-I", "-m", "fabstyle_tools.build", "import", "--rom", str(rom), "--data", d],
        ),
        (
            "patch --from",
            [py, "-I", "-m", "fabstyle_tools.build", "patch", "--data", d, "--from", str(patch)],
        ),
        (
            "game --variant en",
            [
                py, "-I", "-m", "fabstyle_tools.build", "game",
                "--variant", "en", "--data", d, "--sdk", sdk, "--toolchain", tc,
            ],
        ),
        (
            "run --headless",
            [str(data / "cache" / "en" / "FabStyleGame.exe"), "--headless", "--data", d],
        ),
    ]


def reduced_env() -> dict[str, str]:
    """Return a copy of os.environ with PATH reduced to Windows system dirs, so the packaged build must not depend on anything on the host PATH."""
    env = dict(os.environ)
    root = os.environ.get("SystemRoot", r"C:\Windows")
    env["PATH"] = f"{root}\\system32;{root}"
    return env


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
    return res.stdout


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Run the packaged-release acceptance pipeline.")
    parser.add_argument("--zip", type=Path, required=True, help="source zip archive")
    parser.add_argument("--rom", type=Path, required=True, help="input rom path")
    parser.add_argument(
        "--patch",
        type=Path,
        default=DEFAULT_PATCH,
        help="patch source folder with exefs/code.ips and romfs",
    )
    parser.add_argument("--keep", action="store_true", help="keep the temp work dir")
    parser.add_argument("--dry-run", action="store_true", help="print the plan only")
    args = parser.parse_args(argv)

    if args.dry_run:
        work = Path("<work>")
    else:
        # Steps run with the package folder as cwd, so every input path must be absolute.
        args.zip, args.rom, args.patch = (p.resolve() for p in (args.zip, args.rom, args.patch))
        work = Path(tempfile.mkdtemp(prefix="fab acc Niccolò "))

    try:
        root = work / "Prog Ünï"
        pkg = root / args.zip.stem
        data = work / "Fab Niccolò test"

        plan = build_plan(pkg, args.rom, args.patch, data)

        if args.dry_run:
            print(f"step 1 extract: {args.zip} -> {root}")
            for i, (label, cmd) in enumerate(plan, start=2):
                print(f"step {i} {label}: {' '.join(cmd)}")
            return 0

        try:
            zipfile.ZipFile(args.zip).extractall(root)
            env = reduced_env()
            out = ""
            for label, cmd in plan:
                out = run_step(label, cmd, env, pkg)
            if M1_LINE not in out:
                print(f"error: expected line not found in output: {M1_LINE!r}", file=sys.stderr)
                return 1
            print(f"M1 OK: {M1_LINE}")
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
