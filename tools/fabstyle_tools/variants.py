"""Code variants: python -I -m fabstyle_tools.variants <assets_dir> <mods_dir> <out_dir> <jp|en>

Writes only the requested variant, atomically, so jp and en can build in parallel.
The English game runs the Japanese code: its text comes from the RomFS files in mods/."""
import hashlib
import os
import sys
from pathlib import Path

from .extract import CODE_LENGTH, CODE_SHA256


def _check(what: str, data: bytes, expected: str) -> None:
    found = hashlib.sha256(data).hexdigest()
    if found != expected:
        raise ValueError(f"{what} sha256 mismatch: found {found}, expected {expected}")


def build_variant(name: str, assets: Path, mods: Path | None = None) -> bytes:
    if name not in ("jp", "en"):
        raise ValueError(f"unknown variant {name!r}, expected 'jp' or 'en'")
    base = (Path(assets) / "exefs" / "code.bin").read_bytes()
    if len(base) != CODE_LENGTH:
        raise ValueError(f"code.bin length {len(base):#x}, expected {CODE_LENGTH:#x}")
    _check("jp code.bin", base, CODE_SHA256)
    return base


def write_atomic(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.parent / (path.name + ".tmp")
    try:
        with open(tmp, "wb") as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        os.replace(tmp, path)
    except BaseException:
        if tmp.exists():
            tmp.unlink()
        raise


def main(argv=None) -> int:
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) != 4:
        print("usage: python -I -m fabstyle_tools.variants "
              "<assets_dir> <mods_dir> <out_dir> <jp|en>", file=sys.stderr)
        return 2
    assets, mods, out = map(Path, argv[:3])
    variant = argv[3]
    if variant not in ("jp", "en"):
        print(f"unknown variant {variant!r}", file=sys.stderr)
        return 2
    write_atomic(out / f"code_{variant}.bin", build_variant(variant, assets, mods))
    return 0


if __name__ == "__main__":
    sys.exit(main())
