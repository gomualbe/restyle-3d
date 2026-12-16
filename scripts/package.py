"""Assemble the Windows x64 release package (spec 4.1).

Usage: python -I scripts/package.py --build build/win-mingw --out dist [--version X.Y.Z]

Writes dist/FabStyle-v<ver>-Windows-x64/ (FabStyle.exe, README.txt, LICENSE.txt,
THIRD_PARTY_NOTICES.txt, recomplauncher.json, zakuro/, fonts/, python/, recomp/) and the matching
.zip next to it.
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

# Licenses for code llvm-mingw links into our executables (mingw-w64 CRT, winpthreads).
LLVM_EXTRAS = [
    ("mingw-w64 runtime (CRT)", "x86_64-w64-mingw32/share/mingw32/COPYING.MinGW-w64-runtime.txt"),
    ("winpthreads", "x86_64-w64-mingw32/share/mingw32/COPYING.winpthreads.txt"),
    ("MinGW-w64", "x86_64-w64-mingw32/share/mingw32/COPYING.MinGW-w64.txt"),
]

IGNORE = shutil.ignore_patterns("__pycache__", "*.pyc", "*.egg-info")

# The part of llvm-mingw that 3dsrecomp needs to build the smooth-movies library (x86_64 C only).
RECOMP_CC_BIN = [
    "clang.exe", "clang-23.exe", "ld.lld.exe", "llvm-ar.exe", "libLLVM-23.dll", "libclang-cpp.dll",
    "libc++.dll", "libunwind.dll", "x86_64-w64-windows-gnu.cfg", "x86_64-pc-windows-gnu.cfg",
    "mingw32-common.cfg",
]


@dataclass(frozen=True)
class Sources:
    third_party: Path
    tools: Path
    versions: Path
    license: Path
    readme: Path
    manifest: Path | None = None


def default_sources(repo: Path) -> Sources:
    return Sources(
        third_party=repo / "third_party",
        tools=repo / "tools" / "fabstyle_tools",
        versions=repo / "deps" / "versions.json",
        license=repo / "LICENSE",
        readme=repo / "packaging" / "README.txt",
        manifest=repo / "recomplauncher.json",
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


def assemble_python(src_embed: Path, tools: Path, capstone_pkg: Path, dst: Path) -> None:
    """Copy the embeddable CPython, then place fabstyle_tools and capstone beside python.exe.

    The ._pth file lists "." so both packages are importable under python -I.
    """
    shutil.copytree(src_embed, dst, dirs_exist_ok=True)
    shutil.copytree(tools, dst / "fabstyle_tools", dirs_exist_ok=True, ignore=IGNORE)
    shutil.copytree(capstone_pkg, dst / "capstone", dirs_exist_ok=True, ignore=IGNORE)


def assemble_recomp(tp: Path, dst: Path) -> None:
    """recomp/3dsrecomp.exe plus recomp/llvm-mingw, cut down to the x86_64 C compiler."""
    dst.mkdir(parents=True)
    shutil.copy2(tp / "3dsrecomp" / "bin" / "3dsrecomp.exe", dst / "3dsrecomp.exe")
    shutil.copy2(tp / "3dsrecomp" / "LICENSE", dst / "LICENSE-3dsrecomp.txt")
    src, cc = tp / "llvm-mingw", dst / "llvm-mingw"
    (cc / "bin").mkdir(parents=True)
    for name in RECOMP_CC_BIN:
        shutil.copy2(src / "bin" / name, cc / "bin" / name)
    shutil.copy2(src / "LICENSE.TXT", cc / "LICENSE.TXT")
    shutil.copytree(src / "include", cc / "include", ignore=shutil.ignore_patterns("c++", "*.idl"))
    clang = src / "lib" / "clang"
    for ver in clang.iterdir():
        shutil.copytree(ver / "include", cc / "lib" / "clang" / ver.name / "include")
        rt = cc / "lib" / "clang" / ver.name / "lib" / "windows"
        rt.mkdir(parents=True)
        for f in (ver / "lib" / "windows").glob("*x86_64*"):
            shutil.copy2(f, rt / f.name)
    for sub in ("lib", "share"):
        shutil.copytree(src / "x86_64-w64-mingw32" / sub, cc / "x86_64-w64-mingw32" / sub)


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
                arcname = file_path.relative_to(src_dir).as_posix()  # files at the zip top level
                zf.write(file_path, arcname=arcname)


def dir_size(path: Path) -> int:
    path = Path(path)
    return sum(p.stat().st_size for p in path.rglob("*") if p.is_file())


def assemble(build: Path, out: Path, version: str, src: Sources) -> Path:
    pkg = out / f"FabStyle-v{version}-Windows-x64"
    if pkg.exists():
        shutil.rmtree(pkg)
    pkg.mkdir(parents=True)

    tp = src.third_party

    shutil.copy2(build / "FabStyle.exe", pkg / "FabStyle.exe")
    shutil.copy2(src.readme, pkg / "README.txt")
    shutil.copy2(src.license, pkg / "LICENSE.txt")

    if src.manifest is not None:
        shutil.copy2(src.manifest, pkg / "recomplauncher.json")

    zakuro = pkg / "zakuro"
    zakuro.mkdir()
    shutil.copy2(tp / "zakuro" / "zakuro.exe", zakuro / "zakuro.exe")
    shutil.copy2(tp / "zakuro" / "LICENSE", zakuro / "LICENSE")

    fonts = pkg / "fonts"
    fonts.mkdir()
    shutil.copy2(
        tp / "mplus-rounded" / "MPLUSRounded1c-Medium.ttf",
        fonts / "MPLUSRounded1c-Medium.ttf",
    )
    shutil.copy2(tp / "mplus-rounded" / "OFL.txt", fonts / "OFL.txt")

    assemble_python(
        tp / "cpython-embed", src.tools, tp / "capstone" / "capstone", pkg / "python"
    )

    assemble_recomp(tp, pkg / "recomp")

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
        version = project_version(cmake_text)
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
