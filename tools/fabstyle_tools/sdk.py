"""SDK descriptor writer: python -I -m fabstyle_tools.sdk <sdk_dir> --cc NAME --project-version V
    --versions deps/versions.json [--c-flag F]... [--define D]... [--include-dir P]...
    [--lib ENTRY]... [--link-flag F]...

Writes <sdk_dir>/build.json, the contract consumed by fabstyle_tools.build (game command)."""
import argparse
import hashlib
import json
import sys
from pathlib import Path


def runtime_version(sdk_dir: Path, project_version: str) -> str:
    lib = sdk_dir / "lib"
    files = sorted(p for p in lib.iterdir() if p.is_file())
    if not files:
        raise ValueError("no libraries in " + str(lib))
    h = hashlib.sha256()
    for p in files:
        h.update(p.name.encode("utf-8"))
        h.update(b"\0")
        h.update(p.read_bytes())
        h.update(b"\0")
    return f"{project_version}+{h.hexdigest()[:12]}"


def toolchain_version(versions_json: Path, name: str = "llvm-mingw") -> str:
    data = json.loads(versions_json.read_text(encoding="utf-8"))
    for entry in data["artifacts"]:
        if entry["name"] == name:
            return entry["version"]
    raise ValueError(f"no artifact named {name!r} in {versions_json}")


def write_build_json(sdk_dir: Path, *, cc: str, c_flags: list[str], defines: list[str],
                     include_dirs: list[str], libs: list[str], link_flags: list[str],
                     project_version: str, versions_json: Path) -> dict:
    d = {
        "cc": cc,
        "c_flags": list(c_flags),
        "defines": list(defines),
        "include_dirs": list(include_dirs),
        "libs": list(libs),
        "link_flags": list(link_flags),
        "runtime_version": runtime_version(sdk_dir, project_version),
        "toolchain_version": toolchain_version(versions_json),
    }
    sdk_dir.mkdir(parents=True, exist_ok=True)
    (sdk_dir / "build.json").write_text(json.dumps(d, indent=2) + "\n", encoding="utf-8")
    return d


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(prog="fabstyle_tools.sdk")
    ap.add_argument("sdk_dir", type=Path)
    ap.add_argument("--cc", required=True)
    ap.add_argument("--project-version", required=True)
    ap.add_argument("--versions", required=True, type=Path)
    ap.add_argument("--c-flag", action="append", default=[], dest="c_flags")
    ap.add_argument("--define", action="append", default=[], dest="defines")
    ap.add_argument("--include-dir", action="append", default=[], dest="include_dirs")
    ap.add_argument("--lib", action="append", default=[], dest="libs")
    ap.add_argument("--link-flag", action="append", default=[], dest="link_flags")
    args = ap.parse_args(argv)

    write_build_json(
        args.sdk_dir,
        cc=args.cc,
        c_flags=args.c_flags,
        defines=args.defines,
        include_dirs=args.include_dirs,
        libs=args.libs,
        link_flags=args.link_flags,
        project_version=args.project_version,
        versions_json=args.versions,
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
