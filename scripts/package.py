"""Assemble the Windows x64, macOS arm64 or Linux x64 release package (spec 4.1).

Usage: python -I scripts/package.py --build build/win-mingw --out dist [--version X.Y.Z]
       python3 -I scripts/package.py --platform macos-arm64 --build build/macos-arm64 --out dist
       python3 -I scripts/package.py --platform linux-x64 --build build/linux-x64 --out dist

Linux: dist/FabStyle-v<ver>-Linux-x64/ has the Windows layout with Linux programs and no compiler.
macOS: dist/FabStyle-v<ver>-macOS-arm64/ holds FabStyle.app (zakuro/Zakuro.app, python/, recomp/,
fonts/ under Contents/Resources, where SDL_GetBasePath points), README.txt, LICENSE.txt,
recomplauncher.json and THIRD_PARTY_NOTICES.txt; symlinks and exec bits survive in the zip.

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
import stat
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
    translations: Path | None = None  # translations/, shipped inside fabstyle_tools


def default_sources(repo: Path) -> Sources:
    return Sources(
        third_party=repo / "third_party",
        tools=repo / "tools" / "fabstyle_tools",
        versions=repo / "deps" / "versions.json",
        license=repo / "LICENSE",
        readme=repo / "packaging" / "README.txt",
        manifest=repo / "recomplauncher.json",
        translations=repo / "translations",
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


def copy_translations(translations: Path | None, fabstyle_tools: Path) -> None:
    """Place translations/ where english.default_translations() finds it in a package."""
    if translations is not None:
        # guide.md and glossary.json only serve the translators
        shutil.copytree(translations, fabstyle_tools / "translations",
                        ignore=shutil.ignore_patterns("guide.md", "glossary.json"))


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


def build_notices(entries: list[dict], third_party: Path, llvm_root: Path | None) -> str:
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

    for title, rel in (LLVM_EXTRAS if llvm_root is not None else []):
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
            for name in sorted(filenames + [d for d in dirnames if (Path(root) / d).is_symlink()]):
                file_path = Path(root) / name
                arcname = file_path.relative_to(src_dir).as_posix()  # files at the zip top level
                if file_path.is_symlink():  # stored as a link (unix mode in the high bits)
                    info = zipfile.ZipInfo(arcname)
                    info.create_system = 3
                    info.external_attr = (stat.S_IFLNK | 0o777) << 16
                    zf.writestr(info, os.readlink(file_path))
                elif file_path.is_file():
                    zf.write(file_path, arcname=arcname)  # keeps st_mode (exec bits) on unix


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
    copy_translations(src.translations, pkg / "python" / "fabstyle_tools")

    assemble_recomp(tp, pkg / "recomp")

    entries = json.loads(src.versions.read_text(encoding="utf-8"))["artifacts"]
    (pkg / "THIRD_PARTY_NOTICES.txt").write_text(
        build_notices(for_platform(entries, "windows"), tp, tp / "llvm-mingw"), encoding="utf-8"
    )

    zip_tree(pkg, out / f"{pkg.name}.zip")
    return pkg


def for_platform(entries: list[dict], platform: str) -> list[dict]:
    return [e for e in entries if e.get("platform", "windows") in (platform, "any")]


def assemble_macos(build: Path, out: Path, version: str, src: Sources) -> Path:
    pkg = out / f"FabStyle-v{version}-macOS-arm64"
    if pkg.exists():
        shutil.rmtree(pkg)
    pkg.mkdir(parents=True)
    tp = src.third_party

    app = pkg / "FabStyle.app"
    shutil.copytree(build / "FabStyle.app", app, symlinks=True)
    res = app / "Contents" / "Resources"
    mac_readme = src.readme.with_name("README-macOS.txt")
    shutil.copy2(mac_readme if mac_readme.exists() else src.readme, pkg / "README.txt")
    shutil.copy2(src.license, pkg / "LICENSE.txt")
    if src.manifest is not None:
        shutil.copy2(src.manifest, pkg / "recomplauncher.json")  # beside the .app, for RecompLauncher

    # Zakuro.app keeps only Contents/: a file at a bundle root breaks its code signature.
    zakuro = res / "zakuro"
    shutil.copytree(tp / "zakuro-macos" / "Contents", zakuro / "Zakuro.app" / "Contents", symlinks=True)
    shutil.copy2(tp / "zakuro-macos" / "LICENSE", zakuro / "LICENSE")

    fonts = res / "fonts"
    fonts.mkdir()
    shutil.copy2(tp / "mplus-rounded" / "MPLUSRounded1c-Medium.ttf", fonts / "MPLUSRounded1c-Medium.ttf")
    shutil.copy2(tp / "mplus-rounded" / "OFL.txt", fonts / "OFL.txt")

    py = res / "python"
    shutil.copytree(tp / "cpython-macos", py, symlinks=True, ignore=shutil.ignore_patterns(".sha256"))
    # site-packages stays on sys.path under python -I (only the user site is dropped).
    site = next(py.glob("lib/python3.*/site-packages"))
    shutil.copytree(src.tools, site / "fabstyle_tools", ignore=IGNORE)
    copy_translations(src.translations, site / "fabstyle_tools")
    shutil.copytree(tp / "capstone-macos" / "capstone", site / "capstone", ignore=IGNORE)

    recomp = res / "recomp"
    recomp.mkdir()
    shutil.copy2(tp / "3dsrecomp" / "bin" / "3dsrecomp", recomp / "3dsrecomp")
    shutil.copy2(tp / "3dsrecomp" / "LICENSE", recomp / "LICENSE-3dsrecomp.txt")

    entries = json.loads(src.versions.read_text(encoding="utf-8"))["artifacts"]
    (pkg / "THIRD_PARTY_NOTICES.txt").write_text(
        build_notices(for_platform(entries, "macos-arm64"), tp, None), encoding="utf-8")

    zip_tree(pkg, out / f"{pkg.name}.zip")
    return pkg


def assemble_linux(build: Path, out: Path, version: str, src: Sources) -> Path:
    pkg = out / f"FabStyle-v{version}-Linux-x64"
    if pkg.exists():
        shutil.rmtree(pkg)
    pkg.mkdir(parents=True)
    tp = src.third_party

    shutil.copy2(build / "FabStyle", pkg / "FabStyle")
    linux_readme = src.readme.with_name("README-Linux.txt")
    shutil.copy2(linux_readme if linux_readme.exists() else src.readme, pkg / "README.txt")
    shutil.copy2(src.license, pkg / "LICENSE.txt")
    if src.manifest is not None:
        shutil.copy2(src.manifest, pkg / "recomplauncher.json")

    (pkg / "zakuro").mkdir()
    shutil.copy2(tp / "zakuro-linux" / "zakuro", pkg / "zakuro" / "zakuro")
    shutil.copy2(tp / "zakuro-linux" / "LICENSE", pkg / "zakuro" / "LICENSE")

    (pkg / "fonts").mkdir()
    for name in ("MPLUSRounded1c-Medium.ttf", "OFL.txt"):
        shutil.copy2(tp / "mplus-rounded" / name, pkg / "fonts" / name)

    py = pkg / "python"
    shutil.copytree(tp / "cpython-linux", py, symlinks=True, ignore=shutil.ignore_patterns(".sha256"))
    site = next(py.glob("lib/python3.*/site-packages"))
    shutil.copytree(src.tools, site / "fabstyle_tools", ignore=IGNORE)
    copy_translations(src.translations, site / "fabstyle_tools")
    shutil.copytree(tp / "capstone-linux" / "capstone", site / "capstone", ignore=IGNORE)

    (pkg / "recomp").mkdir()
    shutil.copy2(tp / "3dsrecomp" / "bin" / "3dsrecomp", pkg / "recomp" / "3dsrecomp")
    shutil.copy2(tp / "3dsrecomp" / "LICENSE", pkg / "recomp" / "LICENSE-3dsrecomp.txt")

    entries = json.loads(src.versions.read_text(encoding="utf-8"))["artifacts"]
    (pkg / "THIRD_PARTY_NOTICES.txt").write_text(
        build_notices(for_platform(entries, "linux-x64"), tp, None), encoding="utf-8")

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
    parser.add_argument("--platform", default="windows", choices=["windows", "macos-arm64", "linux-x64"])
    args = parser.parse_args(argv)

    if args.version is None:
        cmake_text = (REPO / "CMakeLists.txt").read_text(encoding="utf-8")
        version = project_version(cmake_text)
    else:
        version = args.version

    build_pkg = {"macos-arm64": assemble_macos, "linux-x64": assemble_linux}.get(args.platform, assemble)
    pkg = build_pkg(args.build, args.out, version, default_sources(REPO))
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
