"""Build the Zakuro we ship: fearkov/zakuro at the pinned tag with packaging/zakuro/*.patch on top.

Usage: python scripts/build_zakuro.py [--platform windows|macos-arm64|linux-x64] [--src DIR] [--dest DIR]

The patches add what the English needs from the emulator (subtitles over the movies and voiced
scenes, read from mods/<title>/subtitles/) and the hook our own menus use (window.patch). The result replaces the release binary fetch_deps put
in third_party/: zakuro/zakuro.exe on Windows, zakuro-linux/zakuro on Linux, the program in zakuro-macos/Contents/MacOS on macOS,
which is then signed ad hoc again. Run it after scripts/fetch_deps.py. Needs git and cargo; on a
windows-gnu Rust it links with third_party/llvm-mingw.
"""
import argparse
import hashlib
import os
import platform
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
URL = "https://github.com/fearkov/zakuro"
TAG = "v0.2.33"
REV = "14e5786904727f8438600741e6b74b65be5e9f42"
PATCHES = sorted((REPO / "packaging" / "zakuro").glob("*.patch"))


class BuildError(Exception):
    pass


def run(cmd, cwd=None, env=None, check=True):
    print("+", " ".join(str(c) for c in cmd), flush=True)
    done = subprocess.run([str(c) for c in cmd], cwd=cwd, env=env)
    if check and done.returncode:
        raise BuildError(f"{cmd[0]} failed ({done.returncode})")
    return done.returncode


def host_platform() -> str:
    return "macos-arm64" if sys.platform == "darwin" and platform.machine() == "arm64" else \
        "linux-x64" if sys.platform == "linux" else "windows"


def cargo() -> str:
    exe = "cargo.exe" if os.name == "nt" else "cargo"
    return shutil.which("cargo") or str(Path.home() / ".cargo" / "bin" / exe)


def checkout(src: Path) -> None:
    """The pinned Zakuro in src, w/ the patches applied once."""
    if not (src / ".git").is_dir():
        src.parent.mkdir(parents=True, exist_ok=True)
        run(["git", "clone", "--depth", "1", "--branch", TAG, URL, src])
    head = subprocess.run(["git", "rev-parse", "HEAD"], cwd=src, capture_output=True, text=True).stdout.strip()
    if head != REV:
        raise BuildError(f"{src} is at {head}, not {TAG} ({REV})")
    # the patches build on each other, so a note of which ones are in instead of trying them backwards
    stamp = src / ".git" / "fabstyle-patches"
    wanted = hashlib.sha256(b"".join(patch.read_bytes().replace(b"\r\n", b"\n") for patch in PATCHES)).hexdigest()
    if stamp.is_file() and stamp.read_text().strip() == wanted:
        return  # all in already
    stamp.unlink(missing_ok=True)
    # an older version of the patches: back to the pinned tree, then the patches as they are now
    run(["git", "reset", "--hard", "--quiet", REV], cwd=src)
    run(["git", "clean", "-fdq", "--exclude=target"], cwd=src)
    for patch in PATCHES:
        run(["git", "apply", "--whitespace=nowarn", patch], cwd=src)
    stamp.write_text(wanted + "\n")


def gnu_env(src: Path, env: dict) -> dict:
    """windows-gnu links thru llvm-mingw, whose runtime has libunwind where gcc has libgcc."""
    rustc = Path(cargo()).with_name("rustc.exe")
    host = subprocess.run([str(rustc), "-vV"], capture_output=True, text=True, env=env).stdout
    if "windows-gnu" not in host:
        return env
    mingw = REPO / "third_party" / "llvm-mingw"
    stubs = src / "target" / "gnu-stubs"
    stubs.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(mingw / "x86_64-w64-mingw32" / "lib" / "libunwind.a", stubs / "libgcc_eh.a")
    if not (stubs / "libgcc.a").exists():
        run([mingw / "bin" / "llvm-ar.exe", "rcs", stubs / "libgcc.a"])
    env = dict(env, PATH=f"{mingw / 'bin'}{os.pathsep}{env['PATH']}")
    env["RUSTFLAGS"] = f"{env.get('RUSTFLAGS', '')} -L {stubs.as_posix()}".strip()
    return env


def build(src: Path, target: str) -> Path:
    env = dict(os.environ)
    env["PATH"] = f"{Path(cargo()).parent}{os.pathsep}{env['PATH']}"
    env["CARGO_PROFILE_RELEASE_DEBUG"] = "0"
    env["CARGO_PROFILE_RELEASE_STRIP"] = "symbols"
    if target == "windows":
        env = gnu_env(src, env)
    run([cargo(), "build", "--release", "--locked", "-p", "zakuro"], cwd=src, env=env)
    out = src / "target" / "release" / ("zakuro.exe" if target == "windows" else "zakuro")
    if not out.is_file():
        raise BuildError(f"no {out}")
    return out


def install(program: Path, target: str, dest: Path) -> Path:
    if target == "windows":
        place = dest / "zakuro" / "zakuro.exe"
        if not place.parent.is_dir():
            raise BuildError(f"{place.parent} is missing: run scripts/fetch_deps.py first")
        shutil.copyfile(program, place)
        return place
    if target == "linux-x64":
        place = dest / "zakuro-linux" / "zakuro"
        if not place.parent.is_dir():
            raise BuildError(f"{place.parent} is missing: run scripts/fetch_deps.py first")
        shutil.copyfile(program, place)
        os.chmod(place, 0o755)
        return place
    bundle = dest / "zakuro-macos"
    programs = [p for p in (bundle / "Contents" / "MacOS").glob("*") if p.is_file()]
    if len(programs) != 1:
        raise BuildError(f"expected one program in {bundle / 'Contents' / 'MacOS'}, found {len(programs)}")
    shutil.copyfile(program, programs[0])
    os.chmod(programs[0], 0o755)
    # codesign takes a bundle by its .app name
    with tempfile.TemporaryDirectory() as tmp:
        app = Path(tmp) / "Zakuro.app"
        shutil.copytree(bundle / "Contents", app / "Contents", symlinks=True)
        run(["codesign", "--force", "--deep", "--sign", "-", app])
        shutil.rmtree(bundle / "Contents")
        shutil.copytree(app / "Contents", bundle / "Contents", symlinks=True)
    return programs[0]


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--platform", default=host_platform(), choices=["windows", "macos-arm64", "linux-x64"])
    ap.add_argument("--src", type=Path, default=REPO / "build" / "zakuro-src")
    ap.add_argument("--dest", type=Path, default=REPO / "third_party")
    args = ap.parse_args(argv)
    try:
        checkout(args.src)
        place = install(build(args.src, args.platform), args.platform, args.dest)
    except BuildError as e:
        print(f"build_zakuro: {e}", file=sys.stderr)
        return 1
    print(f"Zakuro {TAG} with {len(PATCHES)} patch(es) -> {place}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
