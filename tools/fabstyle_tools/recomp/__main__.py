"""CLI: python -I -m fabstyle_tools.recomp <code.bin> <out_dir> [--overrides <json>]"""
import argparse
import json
import sys
from pathlib import Path

from .discover import discover, load_overrides
from .emit import emit_all
from .image import Image


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(prog="fabstyle_tools.recomp")
    ap.add_argument("code", help="path to exefs code.bin")
    ap.add_argument("out_dir", help="directory for the generated C")
    ap.add_argument("--overrides", help="JSON file with extra_starts / not_starts")
    args = ap.parse_args(argv)
    code = Path(args.code).read_bytes()
    overrides = (json.loads(Path(args.overrides).read_text(encoding="utf-8"))
                 if args.overrides else load_overrides())
    funcs = discover(Image(code), overrides)
    manifest = emit_all(code, funcs, args.out_dir)
    print(f"{manifest['function_count']} functions -> {args.out_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
