"""ROM extractor CLI: python -I -m fabstyle_tools.extract <rom.3ds|cia> <out_dir>"""
import hashlib
import json
import sys
from pathlib import Path

from . import blz, ncsd, romfs

PRODUCT_CODE = "CTR-P-AFVJ"
CODE_LENGTH = 0x1C9000
CODE_SHA256 = "584ff53761d99437638c19dc3dcbff84a4832c0f4211b0e2befdfef5e4348375"
CHUNK = 1 << 20


def extract(rom: Path, out: Path) -> None:
    rom, out = Path(rom), Path(out)
    with open(rom, "rb") as f:
        ncch = ncsd.open_ncch(f)
        if ncch.product_code != PRODUCT_CODE:
            raise ValueError(
                f"unexpected product code {ncch.product_code!r}, expected {PRODUCT_CODE}")
        exh = ncsd.parse_exheader(ncch.exheader)
        exh["title_id"] = format(ncch.title_id, "016X")
        exefs = ncsd.read_exefs(f, ncch)
        code = exefs[".code"]
        if exh["code_compressed"]:
            code = blz.decompress(code)
        found = hashlib.sha256(code).hexdigest()
        if len(code) != CODE_LENGTH or found != CODE_SHA256:
            raise ValueError(
                f"code.bin mismatch (modified or patched ROM?): found length "
                f"{len(code):#x} sha256 {found}, expected length {CODE_LENGTH:#x} "
                f"sha256 {CODE_SHA256}")
        efs_dir = out / "exefs"
        efs_dir.mkdir(parents=True, exist_ok=True)
        (efs_dir / "code.bin").write_bytes(code)
        for name in ("banner", "icon", "logo"):
            if name in exefs:
                (efs_dir / f"{name}.bin").write_bytes(exefs[name])
        (out / "exheader.json").write_text(json.dumps(exh, indent=2), encoding="utf-8")

        root = (out / "romfs").resolve()
        for path, off, size in romfs.iter_files(f, ncch.romfs_offset):
            dest = (root / path.lstrip("/")).resolve()
            if root not in dest.parents:
                raise ValueError(f"RomFS path escapes output dir: {path}")
            dest.parent.mkdir(parents=True, exist_ok=True)
            f.seek(off)
            with open(dest, "wb") as o:
                left = size
                while left:
                    buf = f.read(min(CHUNK, left))
                    if not buf:
                        raise ValueError(f"truncated RomFS file {path}")
                    o.write(buf)
                    left -= len(buf)


def main(argv=None) -> int:
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) != 2:
        print("usage: python -I -m fabstyle_tools.extract <rom.3ds> <out_dir>", file=sys.stderr)
        return 2
    extract(Path(argv[0]), Path(argv[1]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
