"""Build orchestrator.

    python -I -m fabstyle_tools.build import --rom <file> --data <dir>
    python -I -m fabstyle_tools.build patch --data <dir> (--download | --from <zip-or-folder>)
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
import signal
import sys
import tempfile
import threading
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

from . import extract, fontpack, patch
from .recomp.__main__ import main as recomp_main
from .variants import IPS_REL, build_variant, write_atomic


class ImportRejected(ValueError):
    pass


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


_phase: str = "import"
_RUNNING: set = set()
_RUNNING_LOCK = threading.Lock()
_LOG_LOCK = threading.Lock()
_CANCEL = threading.Event()
_OUT_LOCK = threading.Lock()
_HARD_EXIT = False  # set with --cancel-on-stdin-eof: skip interpreter shutdown (daemon reader)
_DATA: Path | None = None  # data root of the running command (partial-download cleanup)


def emit(phase: str, progress: float, message: str, log: str | None = None, **extra) -> None:
    global _phase
    _phase = phase
    obj = {"phase": phase, "progress": float(progress), "message": message}
    if log is not None:
        obj["log"] = log
    obj.update(extra)
    with _OUT_LOCK:
        sys.stdout.write(json.dumps(obj, ensure_ascii=True) + "\n")
        sys.stdout.flush()


def emit_error(failed_phase: str, message: str, log: str | None = None) -> None:
    obj = {"phase": "error", "failed_phase": failed_phase, "progress": 1.0, "message": message}
    if log is not None:
        obj["log"] = log
    with _OUT_LOCK:
        sys.stdout.write(json.dumps(obj) + "\n")
        sys.stdout.flush()


def run_logged(argv: list[str], log: Path) -> int:
    log.parent.mkdir(parents=True, exist_ok=True)
    header = "$ " + " ".join(argv) + "\n"

    def _append(text: str) -> None:
        with _LOG_LOCK:
            with open(log, "a", encoding="utf-8") as fh:
                fh.write(header + text)

    if _CANCEL.is_set():
        _append("cancelled before start\n")
        return 130

    out = tempfile.TemporaryFile()
    try:
        proc = subprocess.Popen(argv, stdout=out, stderr=subprocess.STDOUT)
    except OSError as e:
        _append(f"error: cannot start {argv[0]}: {e}\n")
        out.close()
        return 127

    with _RUNNING_LOCK:
        _RUNNING.add(proc)
    try:
        rc = proc.wait()
    finally:
        with _RUNNING_LOCK:
            _RUNNING.discard(proc)

    out.seek(0)
    body = out.read().decode("utf-8", errors="replace")
    out.close()
    _append(body)
    return rc


def cancel_all() -> None:
    _CANCEL.set()
    with _RUNNING_LOCK:
        procs = list(_RUNNING)
    for p in procs:
        if os.name == "nt":
            try:
                subprocess.run(
                    ["taskkill", "/T", "/F", "/PID", str(p.pid)],
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL,
                    check=False,
                )
            except OSError:
                pass
        try:
            p.terminate()
        except OSError:
            pass


def compile_all(sources: list[Path], cc_argv: list[str], flags: list[str], out_dir: Path,
                jobs: int, log: Path, on_progress=None) -> list[Path]:
    out_dir.mkdir(parents=True, exist_ok=True)
    objs = [out_dir / (s.stem + ".o") for s in sources]

    pool = ThreadPoolExecutor(max_workers=max(1, jobs))
    futs = {
        pool.submit(run_logged, cc_argv + flags + ["-c", str(s), "-o", str(o)], log): s
        for s, o in zip(sources, objs)
    }

    done = 0
    try:
        for fut in as_completed(futs):
            done += 1
            if on_progress is not None:
                on_progress(done, len(sources))
            rc = fut.result()
            if _CANCEL.is_set():
                raise BuildError("compile", "compile cancelled", log)
            if rc != 0:
                raise BuildError(
                    "compile", f"compile failed: {futs[fut].name} exited {rc}; see log", log
                )
    except BaseException:
        for other in futs:
            other.cancel()
        cancel_all()
        raise
    finally:
        pool.shutdown(wait=True)

    return objs


def write_variant_c(gen_dir: Path, variant: str) -> None:
    """Write gen_dir/variant.c declaring which game variant the generated C belongs to."""
    if variant == "en":
        value = 1
    elif variant == "jp":
        value = 0
    else:
        raise ValueError(f"unknown variant: {variant}")

    gen_dir.mkdir(parents=True, exist_ok=True)
    write_atomic(gen_dir / "variant.c", f"extern const int fab_game_variant_en = {value};\n".encode("ascii"))


def run_game(variant: str, data: Path, sdk_dir: Path, toolchain: Path, jobs: int) -> int:
    assets = data / "assets"
    mods = data / "mods"
    cache = data / "cache" / variant
    log = data / "logs" / "build.log"

    emit("sdk", 0.0, "reading sdk")
    sdk = load_sdk(sdk_dir)
    sdk_hash = hashlib.sha256((sdk_dir / "build.json").read_bytes()).hexdigest()[:12]

    if not (assets / "exefs" / "code.bin").exists():
        raise BuildError("import", "no imported ROM; run import first")
    if variant == "en" and not (mods / IPS_REL).exists():
        raise BuildError("patch", f"English patch is missing: {mods / IPS_REL}")
    # Movies installed before the movie fix existed are fixed here; already-fixed movies are left alone.
    if variant == "en":
        emit("movies", 0.0, "checking movies")
        try:
            patch.fix_staged_movies((mods / IPS_REL).parents[1], lambda f, m: emit("movies", f, m))
        except patch.PatchError as e:
            raise BuildError("movies", f"{e}; re-run the English patch step") from e

    emit("variant", 0.0, f"building {variant}")
    try:
        code = build_variant(variant, assets, mods)
    except ValueError as e:
        raise BuildError("variant", str(e)) from e

    code_sha = hashlib.sha256(code).hexdigest()
    key = cache_key(
        code_sha,
        f"{sdk['runtime_version']}+{sdk_hash}",
        sdk["toolchain_version"],
    )

    code_path = cache / "code.bin"
    manifest = read_manifest(cache)
    if (
        isinstance(manifest, dict)
        and manifest.get("cache_key") == key
        and (cache / "FabStyleGame.exe").exists()
        and code_path.exists()
    ):
        emit("done", 1.0, "up to date")
        return 0

    (cache / "manifest.json").unlink(missing_ok=True)
    write_atomic(code_path, code)

    emit("recomp", 0.0, "generating C")
    gen = cache / "gen"
    shutil.rmtree(gen, ignore_errors=True)
    rc = generate_c(code_path, gen, log)
    if rc != 0:
        raise BuildError("recomp", f"recomp failed: exit {rc}", log)
    write_variant_c(gen, variant)

    cc = tool_argv(toolchain, sdk["cc"])
    flags = (
        sdk["c_flags"]
        + [f"-D{d}" for d in sdk["defines"]]
        + [f"-I{p}" for p in list(sdk["include_dirs"]) + [str(gen)]]
    )
    objs = compile_all(
        sorted(gen.glob("*.c")),
        cc,
        flags,
        cache / "obj",
        jobs,
        log,
        on_progress=lambda d, t: emit("compile", d / t, f"{d}/{t} units"),
    )

    emit("link", 0.0, "linking")
    link_exe(cc, sdk["link_flags"], objs, sdk["libs"], cache / "FabStyleGame.exe", log)

    write_atomic(
        cache / "manifest.json",
        json.dumps(
            {
                "cache_key": key,
                "variant": variant,
                "code_sha256": code_sha,
                "runtime_version": sdk["runtime_version"],
                "toolchain_version": sdk["toolchain_version"],
            },
            indent=2,
        ).encode("utf-8"),
    )

    emit("done", 1.0, f"{variant} built: {cache / 'FabStyleGame.exe'}")
    return 0


def run_patch_cmd(data: Path, download: bool, src: Path | None) -> int:
    def relay(fraction, message, done=None, total=None):
        if done is None:
            emit("patch", fraction, message)
        else:
            emit("patch", fraction, message, bytes=done, total=total)

    try:
        patch.run_patch(data, download=download, src=src, emit=relay)
    except patch.PatchError as e:
        raise BuildError("patch", str(e)) from e

    emit("done", 1.0, "english patch installed")
    return 0


PREPARED = "prepared-0.3.0"
TITLE = "0004000000071D00"


class WrongInput(Exception):
    """The player's dump cannot be used."""


def run_prepare(rom: Path, data: Path, english: bool, patch_from: Path | None) -> int:
    """Validate a dump and prepare the Zakuro data folder for it (English patch or Japanese)."""

    def relay(fraction, message, done=None, total=None):
        """Forward a patch progress event to the phase emitter."""
        if done is None:
            emit("patch", fraction, message)
        else:
            emit("patch", fraction, message, bytes=done, total=total)

    data.mkdir(parents=True, exist_ok=True)
    marker = data / PREPARED
    marker.unlink(missing_ok=True)
    emit("check", 0.0, "checking your dump")
    try:
        extract.check_dump(rom)
    except ValueError as e:
        raise WrongInput(str(e)) from e
    if english or patch_from is not None:
        try:
            patch.run_patch(data, download=patch_from is None, src=patch_from, emit=relay)
        except patch.PatchError as e:
            raise BuildError("patch", str(e)) from e
        emit("fontpack", 0.9, "sharpening the font")
        try:
            fontpack.install_from_rom(rom, data / "mods" / TITLE)
        except (OSError, ValueError) as e:
            raise BuildError("fontpack", str(e)) from e
        variant = "en"
    else:
        shutil.rmtree(data / "mods" / TITLE, ignore_errors=True)
        variant = "jp"
    marker.write_text(variant + "\n", encoding="utf-8")
    emit("done", 1.0, f"ready ({variant})")
    return 0


def _dispatch(args) -> int:
    global _phase, _DATA
    _CANCEL.clear()
    _DATA = args.data
    # A download cancelled earlier (process killed) leaves partial files; drop them on every start.
    patch.cleanup_partial(args.data / "mods")
    if args.cmd == "prepare":
        _phase = "check"
        return run_prepare(args.rom, args.data, args.english, args.patch_from)
    if args.cmd == "import":
        _phase = "import"
        import_rom(args.rom, args.data)
        emit("done", 1.0, "imported")
        return 0
    if args.cmd == "patch":
        _phase = "patch"
        return run_patch_cmd(args.data, args.download, args.src)
    _phase = "sdk"
    return run_game(
        args.variant,
        args.data,
        args.sdk,
        args.toolchain,
        args.jobs,
    )


def _raise_interrupt(signum, frame) -> None:
    raise KeyboardInterrupt


def watch_stdin_eof(fd, on_eof) -> None:
    """Calls on_eof once the launcher closes our stdin (its cancel signal)."""
    while True:
        chunk = os.read(fd, 4096)
        if not chunk:
            break
    on_eof()


def _on_stdin_eof() -> None:
    """Cancel from the launcher: kill children, report the error line, exit without a manifest."""
    _CANCEL.set()
    cancel_all()
    patch.abort_download()
    if _DATA is not None:
        try:
            patch.cleanup_partial(_DATA / "mods")
        except OSError:
            pass
    emit_error(_phase, "cancelled: launcher closed stdin")
    os._exit(130)


def start_stdin_watch(args) -> None:
    global _HARD_EXIT
    if getattr(args, "cancel_on_stdin_eof", False):
        _HARD_EXIT = True
        threading.Thread(target=watch_stdin_eof, args=(sys.stdin.fileno(), _on_stdin_eof),
                         daemon=True).start()


def cancel_signals() -> list[int]:
    """Signals that cancel a running build; Windows CTRL_BREAK arrives as SIGBREAK."""
    signals = [signal.SIGTERM]
    if hasattr(signal, "SIGBREAK"):
        signals.append(signal.SIGBREAK)
    return signals


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(prog="fabstyle_tools.build")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_imp = sub.add_parser("import")
    p_imp.add_argument("--rom", required=True, type=Path)
    p_imp.add_argument("--data", required=True, type=Path)
    p_imp.add_argument("--cancel-on-stdin-eof", action="store_true")

    p_patch = sub.add_parser("patch")
    p_patch.add_argument("--data", required=True, type=Path)
    src_group = p_patch.add_mutually_exclusive_group(required=True)
    src_group.add_argument("--download", action="store_true")
    src_group.add_argument("--from", dest="src", type=Path)
    p_patch.add_argument("--cancel-on-stdin-eof", action="store_true")

    p_prep = sub.add_parser("prepare")
    p_prep.add_argument("--rom", required=True, type=Path)
    p_prep.add_argument("--data", required=True, type=Path)
    lang = p_prep.add_mutually_exclusive_group()
    lang.add_argument("--english", action="store_true")
    lang.add_argument("--patch-from", dest="patch_from", type=Path)
    p_prep.add_argument("--cancel-on-stdin-eof", action="store_true")

    p_game = sub.add_parser("game")
    p_game.add_argument("--variant", required=True, choices=["jp", "en"])
    p_game.add_argument("--data", required=True, type=Path)
    p_game.add_argument("--sdk", required=True, type=Path)
    p_game.add_argument("--toolchain", required=True, type=Path)
    p_game.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    p_game.add_argument("--cancel-on-stdin-eof", action="store_true")

    args = ap.parse_args(argv)
    start_stdin_watch(args)

    prev = {sig: signal.signal(sig, _raise_interrupt) for sig in cancel_signals()}
    try:
        return _dispatch(args)
    except BuildError as e:
        emit_error(e.phase, str(e), log=str(e.log) if e.log is not None else None)
        return 1
    except ImportRejected as e:
        emit_error("import", str(e))
        return 1
    except WrongInput as e:
        emit_error("check", str(e))
        # The reason may hold a non-ASCII path; the console code page cannot always encode it.
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
        print(f"wrong-input game {e}", flush=True)
        return 2
    except KeyboardInterrupt:
        cancel_all()
        emit_error(_phase, "cancelled: interrupted before completion")
        return 1
    except Exception as e:
        emit_error(_phase, f"{type(e).__name__}: {e}")
        return 1
    finally:
        for sig, handler in prev.items():
            signal.signal(sig, handler)


if __name__ == "__main__":
    _rc = main()
    sys.stdout.flush()
    sys.stderr.flush()
    if _HARD_EXIT:
        os._exit(_rc)  # a daemon thread may still block on stdin; do not finalize the interpreter
    sys.exit(_rc)
