"""Code variants: python -I -m fabstyle_tools.variants <assets_dir> <mods_dir> <out_dir>"""
import hashlib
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


def main(argv=None) -> int:
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) != 3:
        print("usage: python -I -m fabstyle_tools.variants <assets_dir> <mods_dir> <out_dir>",
              file=sys.stderr)
        return 2
    assets, mods, out = map(Path, argv)
    out.mkdir(parents=True, exist_ok=True)
    (out / "code_jp.bin").write_bytes(build_variant("jp", assets, mods))
    if (mods / IPS_REL).exists():
        (out / "code_en.bin").write_bytes(build_variant("en", assets, mods))
    else:
        print(f"warning: {mods / IPS_REL} missing, skipping en variant", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
