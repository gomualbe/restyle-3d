"""Code variants: python -I -m fabstyle_tools.variants <assets_dir> <mods_dir> <out_dir> <jp|en>

Writes only the requested variant, atomically, so jp and en can build in parallel."""
import hashlib
import os
import sys
from pathlib import Path

from . import ips
from .extract import CODE_LENGTH, CODE_SHA256

IPS_REL = Path("0004000000071D00") / "exefs" / "code.ips"
IPS_SHA256 = "b5802567767d73b250b63d65c19298e05ca2622b160e818f33a6437652c728c1"
EN_SHA256 = "d44f4b99941b5104b631947a6531bba3c4d4adb3f136814dcc167053868a0f88"


def _check(what: str, data: bytes, expected: str) -> None:
    found = hashlib.sha256(data).hexdigest()
    if found != expected:
        raise ValueError(f"{what} sha256 mismatch: found {found}, expected {expected}")


def build_variant(name: str, assets: Path, mods: Path) -> bytes:
    if name not in ("jp", "en"):
        raise ValueError(f"unknown variant {name!r}, expected 'jp' or 'en'")
    base = (Path(assets) / "exefs" / "code.bin").read_bytes()
    if len(base) != CODE_LENGTH:
        raise ValueError(f"code.bin length {len(base):#x}, expected {CODE_LENGTH:#x}")
    _check("jp code.bin", base, CODE_SHA256)
    if name == "jp":
        return base
    patch = (Path(mods) / IPS_REL).read_bytes()
    _check("code.ips", patch, IPS_SHA256)
    out = ips.apply(base, patch)
    if len(out) != CODE_LENGTH:
        raise ValueError(f"patched length {len(out):#x}, expected {CODE_LENGTH:#x}")
    _check("en code.bin", out, EN_SHA256)
    return out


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
    if variant == "en" and not (mods / IPS_REL).exists():
        print(f"error: {mods / IPS_REL} missing", file=sys.stderr)
        return 2
    write_atomic(out / f"code_{variant}.bin", build_variant(variant, assets, mods))
    return 0


if __name__ == "__main__":
    sys.exit(main())
