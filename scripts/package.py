"""Assemble the Windows x64, macOS arm64 or Linux x64 release package.

Usage: python -I scripts/package.py [--platform windows|macos-arm64|linux-x64] [--build build/app/release]
           [--out dist] [--version X.Y.Z]
       python -I scripts/package.py --print-version

Takes the program scripts/build_app.py built and what scripts/fetch_deps.py put in third_party/.
Windows: dist/FabStyle-v<ver>-Windows-x64/ (FabStyle.exe, README.txt, LICENSE.txt, THIRD_PARTY_NOTICES.txt,
recomplauncher.json, fonts/, python/, recomp/) and the matching .zip next to it.
Linux: the same layout with Linux programs, plus the same files as one .AppImage.
macOS: FabStyle.app holds fonts/, python/ and recomp/ in Contents/Resources and MoltenVK in
Contents/Frameworks; the papers are next to it. Symlinks and exec bits survive in the zips.
Stdlib only. Every package goes through scripts/check_package.py here.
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
import tempfile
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


def project_version(cargo_text: str) -> str:
    """The version in app/Cargo.toml, which the program shows."""
    match = re.search(r'^version = "(\d+(?:\.\d+)*)"', cargo_text, re.MULTILINE)
    if not match:
        raise ValueError("no version in app/Cargo.toml")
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


def new_folder(path: Path) -> Path:
    if path.exists():
        shutil.rmtree(path)
    path.mkdir(parents=True)
    return path


def assemble(build: Path, out: Path, version: str, src: Sources) -> Path:
    pkg = new_folder(out / f"FabStyle-v{version}-Windows-x64")
    tp = src.third_party
    shutil.copy2(build / "FabStyle.exe", pkg / "FabStyle.exe")
    copy_papers(pkg, src, "README.txt")
    copy_fonts(tp, pkg / "fonts")
    assemble_python(tp / "cpython-embed", src.tools, tp / "capstone" / "capstone", pkg / "python")
    copy_translations(src.translations, pkg / "python" / "fabstyle_tools")
    assemble_recomp(tp, pkg / "recomp")
    write_notices(pkg, build, src, "windows")

    zip_tree(pkg, out / f"{pkg.name}.zip")
    return pkg


def for_platform(entries: list[dict], platform: str) -> list[dict]:
    """What goes in that platform's package; "shipped": false marks what only builds things."""
    return [e for e in entries if e.get("platform", "windows") in (platform, "any") and e.get("shipped", True)]


def write_notices(pkg: Path, build: Path, src: Sources, platform: str) -> None:
    entries = json.loads(src.versions.read_text(encoding="utf-8"))["artifacts"]
    llvm = src.third_party / "llvm-mingw" if platform == "windows" else None
    text = build_notices(for_platform(entries, platform), src.third_party, llvm)
    crates = (build / "crates-notices.txt").read_text(encoding="utf-8")  # from scripts/build_app.py, Zakuro included
    (pkg / "THIRD_PARTY_NOTICES.txt").write_text(text + "\n" + crates, encoding="utf-8")


def copy_fonts(tp: Path, dst: Path) -> None:
    dst.mkdir()
    for name in ("MPLUSRounded1c-Medium.ttf", "OFL.txt"):
        shutil.copy2(tp / "mplus-rounded" / name, dst / name)


def assemble_unix_tools(src: Sources, system: str, dst: Path) -> None:
    """python/ with fabstyle_tools and capstone, and recomp/3dsrecomp, for macOS or Linux."""
    tp, py = src.third_party, dst / "python"
    shutil.copytree(tp / f"cpython-{system}", py, symlinks=True, ignore=shutil.ignore_patterns(".sha256"))
    # site-packages stays on sys.path under python -I (only the user site is dropped).
    site = next(py.glob("lib/python3.*/site-packages"))
    shutil.copytree(src.tools, site / "fabstyle_tools", ignore=IGNORE)
    copy_translations(src.translations, site / "fabstyle_tools")
    shutil.copytree(tp / f"capstone-{system}" / "capstone", site / "capstone", ignore=IGNORE)

    recomp = dst / "recomp"
    recomp.mkdir()
    shutil.copy2(tp / "3dsrecomp" / "bin" / "3dsrecomp", recomp / "3dsrecomp")
    shutil.copy2(tp / "3dsrecomp" / "LICENSE", recomp / "LICENSE-3dsrecomp.txt")


def copy_papers(pkg: Path, src: Sources, readme: str) -> None:
    own = src.readme.with_name(readme)
    shutil.copy2(own if own.exists() else src.readme, pkg / "README.txt")
    shutil.copy2(src.license, pkg / "LICENSE.txt")
    if src.manifest is not None:  # beside the program, for RecompLauncher
        shutil.copy2(src.manifest, pkg / "recomplauncher.json")


def make_icns(png: Path, out: Path) -> None:
    """The Mac icon at every size, with the system's own sips and iconutil."""
    with tempfile.TemporaryDirectory() as tmp:
        icons = Path(tmp) / "icon.iconset"
        icons.mkdir()
        for size in (16, 32, 128, 256, 512):
            for name, px in ((f"icon_{size}x{size}.png", size), (f"icon_{size}x{size}@2x.png", size * 2)):
                subprocess.run(["sips", "-z", str(px), str(px), str(png), "--out", str(icons / name)],
                               check=True, stdout=subprocess.DEVNULL)
        subprocess.run(["iconutil", "-c", "icns", str(icons), "-o", str(out)], check=True)


def mac_bundle(build: Path, version: str, src: Sources, app: Path, icns=make_icns) -> Path:
    """FabStyle.app with the program, its icon and MoltenVK (Vulkan on a Mac), where Zakuro looks for it."""
    contents = app / "Contents"
    for name in ("MacOS", "Resources", "Frameworks"):
        (contents / name).mkdir(parents=True)
    shutil.copy2(build / "FabStyle", contents / "MacOS" / "FabStyle")
    shutil.copy2(src.third_party / "moltenvk" / "MoltenVK" / "dynamic" / "dylib" / "macOS" / "libMoltenVK.dylib",
                 contents / "Frameworks" / "libMoltenVK.dylib")
    plist = (REPO / "packaging" / "Info.plist.in").read_text(encoding="utf-8").replace("@VERSION@", version)
    (contents / "Info.plist").write_text(plist, encoding="utf-8")
    icns(REPO / "packaging" / "icon.png", contents / "Resources" / "icon.icns")
    return contents / "Resources"


def assemble_macos(build: Path, out: Path, version: str, src: Sources, icns=make_icns) -> Path:
    pkg = new_folder(out / f"FabStyle-v{version}-macOS-arm64")
    res = mac_bundle(build, version, src, pkg / "FabStyle.app", icns)
    copy_papers(pkg, src, "README-macOS.txt")
    copy_fonts(src.third_party, res / "fonts")
    assemble_unix_tools(src, "macos", res)
    write_notices(pkg, build, src, "macos-arm64")
    shutil.copy2(pkg / "THIRD_PARTY_NOTICES.txt", res / "THIRD_PARTY_NOTICES.txt")  # the About page opens it

    if sys.platform == "darwin":  # for nobody, but sealed whole: Open Anyway then works
        subprocess.run(["codesign", "--force", "--sign", "-", str(res.parent / "Frameworks" / "libMoltenVK.dylib")], check=True)
        subprocess.run(["codesign", "--force", "--sign", "-", str(res.parents[1])], check=True)

    zip_tree(pkg, out / f"{pkg.name}.zip")
    return pkg


# Other systems' C libraries, C++ and the manual: 3dsrecomp's C needs none of them.
ZIG_LEFT_OUT = {".sha256", "doc", "lib/docs", "lib/libcxx", "lib/libcxxabi", "lib/libtsan",
                *(f"lib/libc/{n}" for n in ("darwin", "freebsd", "mingw", "musl", "netbsd", "openbsd", "wasi"))}


def assemble_linux(build: Path, out: Path, version: str, src: Sources) -> Path:
    pkg = new_folder(out / f"FabStyle-v{version}-Linux-x64")
    tp = src.third_party
    shutil.copy2(build / "FabStyle", pkg / "FabStyle")
    copy_papers(pkg, src, "README-Linux.txt")
    copy_fonts(tp, pkg / "fonts")
    assemble_unix_tools(src, "linux", pkg)
    # Zig's C compiler with its own libc, for the smooth movies: a Steam Deck has none
    zig, src_zig = pkg / "recomp" / "zig", tp / "zig-linux"
    shutil.copytree(src_zig, zig, symlinks=True, ignore=lambda folder, names: {
        n for n in names if (Path(folder) / n).relative_to(src_zig).as_posix() in ZIG_LEFT_OUT})
    (zig / "cc").write_bytes((REPO / "packaging" / "linux" / "cc").read_bytes().replace(b"\r\n", b"\n"))
    (zig / "cc").chmod(0o755)
    write_notices(pkg, build, src, "linux-x64")

    zip_tree(pkg, out / f"{pkg.name}.zip")
    return pkg


def make_appdir(pkg: Path, dst: Path) -> Path:
    """The Linux package as an AppDir: the same files, plus what an AppImage needs at its top."""
    shutil.copytree(pkg, new_folder(dst), symlinks=True, dirs_exist_ok=True)
    (dst / "recomplauncher.json").unlink(missing_ok=True)  # RecompLauncher installs the zip
    (dst / "AppRun").symlink_to("FabStyle")
    shutil.copy2(REPO / "packaging" / "linux" / "fabstyle.desktop", dst / "fabstyle.desktop")
    shutil.copy2(REPO / "packaging" / "icon.png", dst / "fabstyle.png")
    (dst / ".DirIcon").symlink_to("fabstyle.png")
    return dst


def make_appimage(pkg: Path, work: Path, tp: Path) -> Path:
    """dist/FabStyle-v<ver>-Linux-x64.AppImage from the assembled package."""
    image = pkg.with_name(pkg.name + ".AppImage")
    image.unlink(missing_ok=True)
    tool = next((tp / "appimagetool").glob("*.AppImage"))
    tool.chmod(0o755)
    runtime = tp / "appimage-runtime" / "runtime-x86_64"
    env = dict(os.environ, ARCH="x86_64", APPIMAGE_EXTRACT_AND_RUN="1")  # no FUSE needed to build
    subprocess.run([str(tool), "--no-appstream", "--runtime-file", str(runtime),
                    str(make_appdir(pkg, work / "FabStyle.AppDir")), str(image)], check=True, env=env)
    image.chmod(0o755)
    return image


def run_guard(pkg: Path) -> int:
    return subprocess.run(
        [sys.executable, "-I", str(Path(__file__).with_name("check_package.py")), str(pkg)]
    ).returncode


def zip_within_limit(zip_path: Path, limit: int = 500 * 1024 * 1024) -> bool:
    return zip_path.stat().st_size <= limit


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build and package fabstyle.")
    parser.add_argument("--build", type=Path, default=REPO / "build" / "app" / "release", help="Folder with the built program")
    parser.add_argument("--out", type=Path, default=REPO / "dist",
                        help=f"Output directory (default: {REPO / 'dist'})")
    parser.add_argument("--version", type=str, default=None, help="Package version")
    parser.add_argument("--platform", default="windows", choices=["windows", "macos-arm64", "linux-x64"])
    parser.add_argument("--print-version", action="store_true", help="Print the program's version and stop")
    args = parser.parse_args(argv)

    version = args.version or project_version((REPO / "app" / "Cargo.toml").read_text(encoding="utf-8"))
    if args.print_version:
        print(version)
        return 0

    build_pkg = {"macos-arm64": assemble_macos, "linux-x64": assemble_linux}.get(args.platform, assemble)
    pkg = build_pkg(args.build, args.out, version, default_sources(REPO))
    zip_file = args.out / f"{pkg.name}.zip"

    if run_guard(pkg) != 0 or run_guard(zip_file) != 0:
        print("error: leak guard rejected the package", file=sys.stderr)
        return 1
    if not zip_within_limit(zip_file):
        print("error: zip is over 500 MiB", file=sys.stderr)
        return 1

    if args.platform == "linux-x64":
        with tempfile.TemporaryDirectory(dir=args.out) as work:
            image = make_appimage(pkg, Path(work), REPO / "third_party")
        print(f"AppImage: {image} {image.stat().st_size} bytes")

    print(f"package: {pkg}")
    print(f"zip: {zip_file} {zip_file.stat().st_size} bytes")
    print(f"unpacked: {dir_size(pkg)} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
