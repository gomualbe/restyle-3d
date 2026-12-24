"""Build the FabStyle program (app/): our launcher with the patched Zakuro inside.

Usage: python scripts/build_app.py [--platform windows|macos-arm64|linux-x64] [--test] [--no-checkout]

Puts the pinned Zakuro with packaging/zakuro/*.patch in build/zakuro-src (scripts/build_zakuro.py), then
builds app/ into build/app/release. --test runs its tests instead. --no-checkout uses build/zakuro-src as
it is, to work on the patches. Needs git and cargo; a windows-gnu Rust links with third_party/llvm-mingw.
"""
import argparse
import json
import os
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_zakuro as bz

SRC = bz.REPO / "build" / "zakuro-src"
OUT = bz.REPO / "build" / "app"


TARGETS = {"windows": "x86_64-pc-windows-msvc", "macos-arm64": "aarch64-apple-darwin", "linux-x64": "x86_64-unknown-linux-gnu"}
LICENSE_NAMES = ("license", "licence", "copying", "notice", "unlicense", "copyright")


def crates_in(metadata: dict) -> list[dict]:
    """The packages that end up in the program: normal dependencies only, ours left out."""
    packages = {p["id"]: p for p in metadata["packages"]}
    nodes = {n["id"]: n for n in metadata["resolve"]["nodes"]}
    root = metadata["resolve"]["root"]
    seen, todo = {root}, [root]
    while todo:
        for dep in nodes[todo.pop()]["deps"]:
            if dep["pkg"] not in seen and any(kind["kind"] is None for kind in dep["dep_kinds"]):
                seen.add(dep["pkg"])
                todo.append(dep["pkg"])
    return sorted((packages[i] for i in seen - {root}), key=lambda p: (p["name"], p["version"]))


def license_files(package: dict) -> list[Path]:
    """In the crate's folder, or for a crate in a workspace the first folder above that has some."""
    folder = Path(package["manifest_path"]).parent
    fonts = sorted((folder / "fonts").glob("*.txt"))  # egui has the ones of its fonts there
    places = [folder] if package["source"] else [folder, *list(folder.parents)[:2]]
    for place in places:
        found = sorted(p for p in place.iterdir() if p.is_file() and p.name.lower().startswith(LICENSE_NAMES))
        if found:
            return found + fonts
    return fonts


def crate_notices(packages: list[dict]) -> str:
    """Every crate with its license, then each license text once with the crates it's for."""
    bar = "=" * 64
    lines, texts, bare = [bar, "Rust crates in the program", bar], {}, []
    for p in packages:
        lines.append(f"{p['name']} {p['version']}   {p['license'] or 'see text'}   {p['repository'] or ''}".rstrip())
        files = license_files(p)
        if not files:
            bare.append(f"{p['name']} {p['version']}   by {', '.join(a.split(' <')[0] for a in p['authors']) or 'its contributors'}")
        for path in files:
            text = "\n".join(line.rstrip() for line in path.read_text(encoding="utf-8", errors="replace").strip().splitlines())
            texts.setdefault(text, []).append(f"{p['name']} {p['version']}")
    for text, names in texts.items():
        lines += ["", bar, ", ".join(dict.fromkeys(names)), bar, text]
    if bare:
        lines += ["", bar, "Without a license file of their own: under the licenses named in the list,", "whose texts are in this file", bar, *bare]
    return "\n".join(lines) + "\n"


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--platform", default=bz.host_platform(), choices=["windows", "macos-arm64", "linux-x64"])
    ap.add_argument("--test", action="store_true")
    ap.add_argument("--no-checkout", action="store_true")
    args = ap.parse_args(argv)
    try:
        if not args.no_checkout:
            bz.checkout(SRC)
        env = dict(os.environ, CARGO_TARGET_DIR=str(OUT))
        env["PATH"] = f"{Path(bz.cargo()).parent}{os.pathsep}{env['PATH']}"
        if args.platform == "windows":
            env = bz.gnu_env(SRC, env)
        bz.run([bz.cargo(), "test" if args.test else "build", "--release", "--locked"], cwd=bz.REPO / "app", env=env)
        if not args.test:
            release = OUT / "release"
            if args.platform == "macos-arm64":
                # stripping it changed it: signed again, for nobody, or Apple silicon won't run it
                bz.run(["codesign", "--force", "--sign", "-", release / "FabStyle"])
            listed = subprocess.run([bz.cargo(), "metadata", "--format-version", "1", "--locked", "--filter-platform", TARGETS[args.platform]],
                                    cwd=bz.REPO / "app", env=env, capture_output=True, encoding="utf-8")
            if listed.returncode:
                raise bz.BuildError(f"cargo metadata: {listed.stderr}")
            (release / "crates-notices.txt").write_text(crate_notices(crates_in(json.loads(listed.stdout))), encoding="utf-8", newline="\n")
    except bz.BuildError as e:
        print(f"build_app: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
