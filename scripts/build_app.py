"""Build the FabStyle program (app/): our launcher with the patched Zakuro inside.

Usage: python scripts/build_app.py [--platform windows|macos-arm64|linux-x64] [--test] [--no-checkout]

Puts the pinned Zakuro with packaging/zakuro/*.patch in build/zakuro-src (scripts/build_zakuro.py), then
builds app/ into build/app/release. --test runs its tests instead. --no-checkout uses build/zakuro-src as
it is, to work on the patches. Needs git and cargo; a windows-gnu Rust links with third_party/llvm-mingw.
"""
import argparse
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_zakuro as bz

SRC = bz.REPO / "build" / "zakuro-src"
OUT = bz.REPO / "build" / "app"


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--platform", default=bz.host_platform(), choices=["windows", "macos-arm64", "linux-x64"])
    ap.add_argument("--test", action="store_true")
    ap.add_argument("--no-checkout", action="store_true")
    args = ap.parse_args(argv)
    try:
        if not args.no_checkout:
            bz.checkout(SRC)
        env = dict(os.environ, CARGO_TARGET_DIR=str(OUT))
        env["PATH"] = f"{Path(bz.cargo()).parent}{os.pathsep}{env['PATH']}"
        if args.platform == "windows":
            env = bz.gnu_env(SRC, env)
        bz.run([bz.cargo(), "test" if args.test else "build", "--release", "--locked"], cwd=bz.REPO / "app", env=env)
    except bz.BuildError as e:
        print(f"build_app: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
