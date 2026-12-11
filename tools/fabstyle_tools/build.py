"""Build orchestrator.

    python -I -m fabstyle_tools.build import --rom <file> --data <dir>
    python -I -m fabstyle_tools.build game --variant {jp,en} --data <dir> --sdk <dir> --toolchain <dir> [--jobs N]

stdout is one JSON object per line: {"phase", "progress", "message", "log"?}.
"""
import argparse
import contextlib
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

from . import extract
from .recomp.__main__ import main as recomp_main
from .variants import IPS_REL, build_variant, write_atomic


class ImportRejected(ValueError):
    pass


def emit(phase: str, progress: float, message: str, log: str | None = None) -> None:
    obj = {"phase": phase, "progress": float(progress), "message": message}
    if log is not None:
        obj["log"] = log
    sys.stdout.write(json.dumps(obj, ensure_ascii=False) + "\n")
    sys.stdout.flush()


def cache_key(code_sha256: str, runtime_version: str, toolchain_version: str) -> str:
    payload = "\n".join([code_sha256, runtime_version, toolchain_version])
    return hashlib.sha256(payload.encode("utf-8")).hexdigest()


def import_rom(rom: Path, data: Path) -> None:
    tmp = Path(tempfile.mkdtemp(prefix="fabstyle-import-"))
    try:
        try:
            extract.extract(rom, tmp / "out")
        except (ValueError, struct.error) as e:
            shutil.rmtree(tmp, ignore_errors=True)
            if "encrypted NCCH" in str(e):
                msg = ("encrypted dump rejected: NCCH NoCrypto flag is not set; "
                       "decrypt the dump and try again")
            else:
                msg = str(e)
            raise ImportRejected(msg) from e
        dest = data / "assets"
        data.mkdir(parents=True, exist_ok=True)
        if dest.exists():
            shutil.rmtree(dest)
        shutil.move(str(tmp / "out"), str(dest))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


class BuildError(Exception):
    def __init__(self, phase: str, message: str, log: Path | None = None):
        self.phase = phase
        self.log = log
        super().__init__(message)


def tool_argv(toolchain: Path, cc: str) -> list[str]:
    exe = Path(toolchain) / "bin" / cc
    if os.name == "nt" and not exe.suffix:
        exe = exe.with_suffix(".exe")
    return [str(exe)]


def run_logged(argv: list[str], log: Path) -> int:
    log.parent.mkdir(parents=True, exist_ok=True)
    with open(log, "a", encoding="utf-8") as f:
        f.write("$ " + " ".join(argv) + "\n")
        proc = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        text = (proc.stdout or b"").decode("utf-8", errors="replace")
        f.write(text)
    return proc.returncode


def compile_all(sources, cc_argv, flags, out_dir, jobs, log, on_progress=None):
    out_dir.mkdir(parents=True, exist_ok=True)
    objs = [out_dir / (s.stem + ".o") for s in sources]
    pool = ThreadPoolExecutor(max_workers=max(1, jobs))
    futs = {pool.submit(run_logged, cc_argv + flags + ["-c", str(s), "-o", str(o)], log): s
            for s, o in zip(sources, objs)}
    done = 0
    try:
        for fut in as_completed(futs):
            done += 1
            if on_progress is not None:
                on_progress(done, len(sources))
            rc = fut.result()
            if rc != 0:
                for other in futs:
                    other.cancel()
                pool.shutdown(wait=True)
                raise BuildError("compile",
                                 f"compile failed: {futs[fut].name} exited {rc}; see log", log)
    finally:
        pool.shutdown(wait=True)
    return objs


def load_sdk(sdk: Path) -> dict:
    required = ["cc", "c_flags", "defines", "include_dirs", "libs",
                "link_flags", "runtime_version", "toolchain_version"]
    data = json.loads((sdk / "build.json").read_text(encoding="utf-8"))
    missing = [k for k in required if k not in data]
    if missing:
        raise ValueError(f"build.json missing keys: {sorted(missing)}")
    out = {}
    for key in required:
        value = data[key]
        if key == "include_dirs":
            value = [str(sdk / d) for d in value]
        elif key == "libs":
            value = [e if e.startswith("-") else str(sdk / e) for e in value]
        out[key] = value
    return out


def generate_c(code_path: Path, gen_dir: Path, log: Path) -> int:
    log.parent.mkdir(parents=True, exist_ok=True)
    with open(log, "a", encoding="utf-8") as f:
        with contextlib.redirect_stdout(f):
            result = recomp_main([str(code_path), str(gen_dir)])
    return result


def link_exe(cc_argv: list[str], link_flags: list[str], objs: list[Path], libs: list[str],
             out: Path, log: Path) -> None:
    out.parent.mkdir(parents=True, exist_ok=True)
    argv = cc_argv + link_flags + ["-o", str(out)] + [str(o) for o in objs] + libs
    rc = run_logged(argv, log)
    if rc != 0:
        raise BuildError("link", f"link failed: exit {rc}; see log", log)


def read_manifest(cache: Path) -> dict | None:
    path = cache / "manifest.json"
    if not path.exists():
        return None
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (json.JSONDecodeError, ValueError):
        return None


def run_game(variant: str, data: Path, sdk_dir: Path, toolchain: Path, jobs: int) -> int:
    assets = data / "assets"
    mods = data / "mods"
    cache = data / "cache" / variant
    log = data / "logs" / "build.log"

    sdk = load_sdk(sdk_dir)

    if not (assets / "exefs" / "code.bin").exists():
        raise BuildError("import", "no imported ROM; run import first")
    if variant == "en" and not (mods / IPS_REL).exists():
        raise BuildError("patch", f"English patch is missing: {mods / IPS_REL}")

    emit("variant", 0.0, f"building {variant}", None)
    try:
        code = build_variant(variant, assets, mods)
    except ValueError as e:
        raise BuildError("variant", str(e)) from e

    key = cache_key(hashlib.sha256(code).hexdigest(), sdk["runtime_version"], sdk["toolchain_version"])
    manifest = read_manifest(cache)
    if isinstance(manifest, dict) and manifest.get("cache_key") == key and (cache / "FabStyleGame.exe").exists():
        emit("done", 1.0, "up to date")
        return 0

    (cache / "manifest.json").unlink(missing_ok=True)
    write_atomic(cache / f"code_{variant}.bin", code)

    emit("recomp", 0.0, "generating C")
    gen = cache / "gen"
    shutil.rmtree(gen, ignore_errors=True)
    rc = generate_c(cache / f"code_{variant}.bin", gen, log)
    if rc != 0:
        raise BuildError("recomp", f"recomp failed: exit {rc}", log)

    cc = tool_argv(toolchain, sdk["cc"])
    flags = (sdk["c_flags"] + [f"-D{d}" for d in sdk["defines"]]
             + [f"-I{p}" for p in list(sdk["include_dirs"]) + [str(gen)]])
    srcs = sorted(gen.glob("*.c"))
    objs = compile_all(
        srcs, cc, flags, cache / "obj", jobs, log,
        on_progress=lambda d, t: emit("compile", d / t, f"{d}/{t} units"),
    )

    emit("link", 0.0, "linking")
    link_exe(cc, sdk["link_flags"], objs, sdk["libs"], cache / "FabStyleGame.exe", log)

    write_atomic(cache / "manifest.json", json.dumps({
        "cache_key": key,
        "variant": variant,
        "code_sha256": hashlib.sha256(code).hexdigest(),
        "runtime_version": sdk["runtime_version"],
        "toolchain_version": sdk["toolchain_version"],
    }, indent=2).encode("utf-8"))

    emit("done", 1.0, f"{variant} built: {cache / 'FabStyleGame.exe'}")
    return 0


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(prog="fabstyle_tools.build")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_imp = sub.add_parser("import")
    p_imp.add_argument("--rom", required=True, type=Path)
    p_imp.add_argument("--data", required=True, type=Path)

    p_game = sub.add_parser("game")
    p_game.add_argument("--variant", required=True, choices=["jp", "en"])
    p_game.add_argument("--data", required=True, type=Path)
    p_game.add_argument("--sdk", required=True, type=Path)
    p_game.add_argument("--toolchain", required=True, type=Path)
    p_game.add_argument("--jobs", type=int, default=os.cpu_count() or 1)

    args = ap.parse_args(argv)

    if args.cmd == "import":
        try:
            import_rom(args.rom, args.data)
            emit("done", 1.0, "imported")
            return 0
        except ImportRejected as e:
            emit("error", 1.0, f"import: {e}")
            return 1

    try:
        return run_game(args.variant, args.data, args.sdk, args.toolchain, args.jobs)
    except BuildError as e:
        emit("error", 1.0, f"{e.phase}: {e}",
             log=str(e.log) if e.log is not None else None)
        return 1


if __name__ == "__main__":
    sys.exit(main())
