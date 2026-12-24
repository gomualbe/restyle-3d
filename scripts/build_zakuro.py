"""The Zakuro inside FabStyle: fearkov/zakuro at the pinned tag with packaging/zakuro/*.patch on top.

scripts/build_app.py uses this to put its source in build/zakuro-src. Run by itself it builds plain
Zakuro from it too, into build/zakuro-src/target/release, which scripts/acceptance.py runs headless.

Usage: python scripts/build_zakuro.py

The patches add what the translations need from the emulator (subtitles over the movies and voiced
scenes, read from mods/<title>/subtitles/) and the hook our own menus use (window.patch). Needs git
and cargo; on a windows-gnu Rust it links with third_party/llvm-mingw (scripts/fetch_deps.py).
"""
import argparse
import hashlib
import os
import platform
import shutil
import subprocess
import sys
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


def main(argv=None) -> int:
    argparse.ArgumentParser(description=__doc__.splitlines()[0]).parse_args(argv)
    src = REPO / "build" / "zakuro-src"
    try:
        checkout(src)
        env = dict(os.environ)
        env["PATH"] = f"{Path(cargo()).parent}{os.pathsep}{env['PATH']}"
        if os.name == "nt":
            env = gnu_env(src, env)
        run([cargo(), "build", "--release", "--locked", "-p", "zakuro"], cwd=src, env=env)
    except BuildError as e:
        print(f"build_zakuro: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
