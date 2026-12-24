"""Data-leak guard for a packaged FabStyle release.

Usage: python -I scripts/check_package.py <dir-or-zip> [--repo-root DIR]

Prints one line per offending file ("rel: reason; reason") and exits 1 when any are found,
0 when the package is clean. Checks: forbidden game-data extensions (not under toolchain/ or
python/), NCSD/NCCH magic at offset 0x100, romfs/exefs/title-id path components, and files
over 1 MiB whose SHA-256 matches a file under the local original_assets/ or mods/ folders.
Zip members are streamed without extracting to disk. Stdlib only.
"""
import argparse
import hashlib
import os
import stat
import sys
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]

FORBIDDEN_EXT = {".3ds", ".cci", ".cia", ".cxi", ".app", ".bin", ".ips", ".bcstm", ".moflex",
                 ".g1t", ".g1m", ".g1a"}
EXEMPT_TOP = {"toolchain", "python"}
BAD_PARTS = {"romfs", "exefs", "0004000000071d00"}
MAGICS = (b"NCSD", b"NCCH")
MIN_HASH_SIZE = 1 << 20


def sha256_of(opener) -> str:
    """Return the hex SHA-256 digest of the file returned by opener()."""
    h = hashlib.sha256()
    with opener() as fh:
        while chunk := fh.read(1024 * 1024):
            h.update(chunk)
    return h.hexdigest()


def iter_files(target: Path):
    """Yield (rel_path, size_bytes, opener) for every regular file under target."""
    if target.is_dir():
        for root, dirs, files in os.walk(target):
            dirs.sort()
            for name in sorted(files):
                path = Path(root) / name
                try:
                    st = os.stat(path)
                except OSError:
                    continue
                if not stat.S_ISREG(st.st_mode):
                    continue
                rel = path.relative_to(target).as_posix()
                yield rel, st.st_size, lambda p=path: open(p, "rb")
    elif target.suffix.lower() == ".zip":
        with zipfile.ZipFile(target) as zf:
            infos = [i for i in zf.infolist() if not i.filename.endswith("/")]
            names = [i.filename for i in infos]

            strip = bool(names) and all("/" in n for n in names)
            if strip:
                roots = {n.split("/", 1)[0] for n in names}
                if len(roots) != 1:
                    strip = False

            for info in infos:
                rel = info.filename
                if strip:
                    rel = rel.split("/", 1)[1]
                yield rel, info.file_size, lambda i=info: zf.open(i)


def name_reasons(rel: str) -> list[str]:
    """Return human-readable reasons why `rel` is a forbidden path, if any."""
    reasons: list[str] = []
    parts = rel.split("/")

    top = parts[0]
    # macOS: the bundled tools live in FabStyle.app/Contents/Resources/<top>/...
    if len(parts) > 3 and top.endswith(".app") and parts[1:3] == ["Contents", "Resources"]:
        top = parts[3]
    last = parts[-1].lower()

    # Zig brings its own C libraries, with names of all kinds
    bundled = top in EXEMPT_TOP or "recomp/zig/" in rel
    if not bundled and any(
        last.endswith(ext) and len(last) > len(ext) for ext in FORBIDDEN_EXT
    ):
        reasons.append("forbidden extension")

    if any(part.lower() in BAD_PARTS for part in parts):
        reasons.append("forbidden path component")

    return reasons


def content_reasons(size: int, opener, hashes: set[str]) -> list[str]:
    reasons: list[str] = []
    with opener() as fh:
        head = fh.read(0x104)
    if head[0x100:0x104] in MAGICS:
        reasons.append("NCSD/NCCH magic at 0x100")
    if size > MIN_HASH_SIZE and sha256_of(opener) in hashes:
        reasons.append("matches a local asset hash")
    return reasons


def local_hashes(roots: list[Path]) -> set[str]:
    """SHA-256 of every regular file under `roots` larger than MIN_HASH_SIZE."""
    hashes: set[str] = set()
    for root in roots:
        if not root.is_dir():
            continue
        for path in root.rglob("*"):
            try:
                if not path.is_file():
                    continue
                size = path.stat().st_size
            except OSError:
                continue
            if size > MIN_HASH_SIZE:
                hashes.add(sha256_of(lambda p=path: open(p, "rb")))
    return hashes


def scan(target: Path, hashes: set[str]) -> dict[str, list[str]]:
    result: dict[str, list[str]] = {}
    for rel, size, opener in iter_files(target):
        reasons = name_reasons(rel) + content_reasons(size, opener, hashes)
        if reasons:
            result[rel] = reasons
    return result


def target_error(target: Path) -> str | None:
    """Return None if target is an existing directory or .zip file, else an error message."""
    try:
        if target.is_dir():
            return None
        if target.is_file() and target.suffix.lower() == ".zip":
            return None
    except OSError:
        pass
    return f"error: {target} is not an existing directory or .zip file"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("target", type=Path)
    parser.add_argument("--repo-root", type=Path, default=REPO)
    args = parser.parse_args(argv)

    err = target_error(args.target)
    if err:
        print(err, file=sys.stderr)
        return 2
    if next(iter(iter_files(args.target)), None) is None:
        print(f"error: nothing to scan in {args.target}", file=sys.stderr)
        return 2

    hashes = local_hashes([args.repo_root / "original_assets", args.repo_root / "mods"])
    offenders = scan(args.target, hashes)

    for rel, reasons in offenders.items():
        print(f"{rel}: {'; '.join(reasons)}")

    return 1 if offenders else 0


if __name__ == "__main__":
    raise SystemExit(main())
