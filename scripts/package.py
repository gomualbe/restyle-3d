"""Assemble the Windows x64 release package (spec 4.1).

Usage: python -I scripts/package.py --build build/win-mingw --out dist [--version X.Y.Z]

Writes dist/FabStyle-<ver>-windows-x64/ (FabStyle.exe, README.txt, LICENSE.txt,
THIRD_PARTY_NOTICES.txt, sdk/, toolchain/, python/) and the matching .zip next to it.
Stdlib only. Run scripts/check_package.py on the result before shipping it.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import zipfile
from dataclasses import dataclass
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]

BIN_KEEP = [
    r"clang(-\d+)?(\+\+)?\.exe",
    r"ld\.lld\.exe",
    r"lib(LLVM-\d+|clang-cpp|c\+\+|unwind|winpthread-1)\.dll",
    r"(x86_64-w64-windows-gnu|x86_64-pc-windows-gnu|mingw32-common)\.cfg",
]
_KEEP_RE = [re.compile(p) for p in BIN_KEEP]

# Licenses for code llvm-mingw links into our executables (mingw-w64 CRT, winpthreads).
LLVM_EXTRAS = [
    ("mingw-w64 runtime (CRT)", "x86_64-w64-mingw32/share/mingw32/COPYING.MinGW-w64-runtime.txt"),
    ("winpthreads", "x86_64-w64-mingw32/share/mingw32/COPYING.winpthreads.txt"),
    ("MinGW-w64", "x86_64-w64-mingw32/share/mingw32/COPYING.MinGW-w64.txt"),
]

IGNORE = shutil.ignore_patterns("__pycache__", "*.pyc", "*.egg-info")


@dataclass(frozen=True)
class Sources:
    third_party: Path
    tools: Path
    versions: Path
    license: Path
    readme: Path


def default_sources(repo: Path) -> Sources:
    return Sources(
        third_party=repo / "third_party",
        tools=repo / "tools" / "fabstyle_tools",
        versions=repo / "deps" / "versions.json",
        license=repo / "LICENSE",
        readme=repo / "packaging" / "README.txt",
    )


def project_version(cmake_text: str) -> str:
    """Extract the fabstyle project version from CMakeLists text."""
    match = re.search(
        r"project\(\s*fabstyle[^)]*?VERSION\s+(\d+(?:\.\d+)*)",
        cmake_text,
    )
    if not match:
        raise ValueError("no project version in CMakeLists.txt")
    return match.group(1)


def prune_bin(src_bin: Path, dst_bin: Path) -> None:
    """Copy only the files from src_bin whose names match BIN_KEEP into dst_bin."""
    dst_bin.mkdir(parents=True, exist_ok=True)
    for entry in sorted(src_bin.iterdir()):
        if not entry.is_file():
            continue
        name = entry.name
        if any(rx.fullmatch(name) for rx in _KEEP_RE):
            shutil.copy2(entry, dst_bin / name)


def prune_toolchain(src: Path, dst: Path) -> None:
    # 1. Binaries (only the needed ones).
    prune_bin(src / "bin", dst / "bin")

    # 2. C headers.
    shutil.copytree(src / "include", dst / "include", dirs_exist_ok=True)

    # 3. MinGW runtime libraries.
    shutil.copytree(
        src / "x86_64-w64-mingw32" / "lib",
        dst / "x86_64-w64-mingw32" / "lib",
        dirs_exist_ok=True,
    )

    # 4. Clang resource directories: include tree + the builtins archive only.
    clang_res = src / "lib" / "clang"
    for res in sorted(clang_res.iterdir()):
        if not res.is_dir():
            continue

        dst_res = dst / "lib" / "clang" / res.name

        res_include = res / "include"
        if res_include.is_dir():
            shutil.copytree(res_include, dst_res / "include", dirs_exist_ok=True)

        builtins = res / "lib" / "windows" / "libclang_rt.builtins-x86_64.a"
        if builtins.is_file():
            target = dst_res / "lib" / "windows" / builtins.name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(builtins, target)


def assemble_python(src_embed: Path, tools: Path, capstone_pkg: Path, dst: Path) -> None:
    """Copy the embeddable CPython, then place fabstyle_tools and capstone beside python.exe.

    The ._pth file lists "." so both packages are importable under python -I.
    """
    shutil.copytree(src_embed, dst, dirs_exist_ok=True)
    shutil.copytree(tools, dst / "fabstyle_tools", dirs_exist_ok=True, ignore=IGNORE)
    shutil.copytree(capstone_pkg, dst / "capstone", dirs_exist_ok=True, ignore=IGNORE)


def build_notices(entries: list[dict], third_party: Path, llvm_root: Path) -> str:
    def section(name: str, version: str, license_: str, url: str, text: str) -> str:
        bar = "=" * 64
        return "\n".join([
            bar,
            f"{name} {version}   License: {license_}",
            f"Source: {url}",
            bar,
            text.rstrip(),
        ])

    sections = []
    for e in entries:
        path = third_party / e["name"] / e["license_file"]
        text = path.read_text(encoding="utf-8", errors="replace")
        sections.append(section(e["name"], e["version"], e["license"], e["url"], text))

    for title, rel in LLVM_EXTRAS:
        path = llvm_root / rel
        text = path.read_text(encoding="utf-8", errors="replace")
        sections.append(
            section(title, "llvm-mingw runtime (statically linked)",
                    "see text", "llvm-mingw distribution", text)
        )

    return "\n\n".join(sections) + "\n"


def zip_tree(src_dir: Path, zip_path: Path) -> None:
    src_dir = Path(src_dir)
    zip_path = Path(zip_path)

    if not src_dir.is_dir():
        raise NotADirectoryError(f"not a directory: {src_dir}")

    zip_path.parent.mkdir(parents=True, exist_ok=True)

    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for root, dirnames, filenames in os.walk(src_dir):
            dirnames.sort()
            for name in sorted(filenames):
                file_path = Path(root) / name
                if not file_path.is_file():
                    continue
                arcname = file_path.relative_to(src_dir.parent).as_posix()
                zf.write(file_path, arcname=arcname)


def dir_size(path: Path) -> int:
    path = Path(path)
    return sum(p.stat().st_size for p in path.rglob("*") if p.is_file())


def assemble(build: Path, out: Path, version: str, src: Sources) -> Path:
    pkg = out / f"FabStyle-{version}-windows-x64"

    if pkg.exists():
        shutil.rmtree(pkg)
    pkg.mkdir(parents=True)

    tp = src.third_party

    shutil.copy2(build / "FabStyle.exe", pkg / "FabStyle.exe")
    shutil.copy2(src.readme, pkg / "README.txt")
    shutil.copy2(src.license, pkg / "LICENSE.txt")

    shutil.copytree(build / "sdk", pkg / "sdk")

    prune_toolchain(tp / "llvm-mingw", pkg / "toolchain")
    assemble_python(
        tp / "cpython-embed",
        src.tools,
        tp / "capstone" / "capstone",
        pkg / "python",
    )

    entries = json.loads(src.versions.read_text(encoding="utf-8"))["artifacts"]
    (pkg / "THIRD_PARTY_NOTICES.txt").write_text(
        build_notices(entries, tp, tp / "llvm-mingw"), encoding="utf-8"
    )

    zip_tree(pkg, out / f"{pkg.name}.zip")

    return pkg


def run_guard(pkg: Path) -> int:
    return subprocess.run(
        [sys.executable, "-I", str(Path(__file__).with_name("check_package.py")), str(pkg)]
    ).returncode


def zip_within_limit(zip_path: Path, limit: int = 500 * 1024 * 1024) -> bool:
    return zip_path.stat().st_size <= limit


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build and package fabstyle.")
    parser.add_argument("--build", type=Path, required=True, help="Build directory")
    parser.add_argument("--out", type=Path, default=REPO / "dist",
                        help=f"Output directory (default: {REPO / 'dist'})")
    parser.add_argument("--version", type=str, default=None, help="Package version")
    args = parser.parse_args(argv)

    if args.version is None:
        cmake_text = (REPO / "CMakeLists.txt").read_text(encoding="utf-8")
        version = f"{project_version(cmake_text)}-preview"
    else:
        version = args.version

    pkg = assemble(args.build, args.out, version, default_sources(REPO))
    zip_file = args.out / f"{pkg.name}.zip"

    if run_guard(pkg) != 0 or run_guard(zip_file) != 0:
        print("error: leak guard rejected the package", file=sys.stderr)
        return 1
    if not zip_within_limit(zip_file):
        print("error: zip is over 500 MiB", file=sys.stderr)
        return 1

    print(f"package: {pkg}")
    print(f"zip: {zip_file} {zip_file.stat().st_size} bytes")
    print(f"unpacked: {dir_size(pkg)} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
