import http.server
import os
import json
import re
import struct
import subprocess
import sys
import threading
import time
from pathlib import Path

import pytest

from fabstyle_tools import build, sdk

REPO = Path(__file__).resolve().parents[2]
M2_LINE = re.compile(
    r"^M2: frame loop reached \(120 vblank waits\) thread=\d+ pc=0x[0-9A-F]{8}$", re.MULTILINE)


def _ncch(product=b"CTR-P-AFVJ", nocrypto=True):
    h = bytearray(0x200)
    h[0x100:0x104] = b"NCCH"
    h[0x150:0x150 + len(product)] = product
    if nocrypto:
        h[0x18F] = 0x04
    return bytes(h)


def _cia(ncch):
    hdr = bytearray(0x2020)
    struct.pack_into("<I", hdr, 0, 0x2020)
    struct.pack_into("<III", hdr, 0x08, 0xA00, 0x350, 0xB34)
    off = 0x2040 + 0xA00 + 0x380 + 0xB40
    return bytes(hdr) + bytes(off - 0x2020) + ncch


def test_import_rejects_encrypted(tmp_path):
    rom = tmp_path / "e.cia"
    rom.write_bytes(_cia(_ncch(nocrypto=False)))
    data = tmp_path / "data"
    with pytest.raises(build.ImportRejected, match="NoCrypto"):
        build.import_rom(rom, data)
    assert not data.exists()


def test_import_rejects_wrong_product(tmp_path):
    rom = tmp_path / "w.cia"
    rom.write_bytes(_cia(_ncch(product=b"CTR-P-XXXX")))
    data = tmp_path / "data"
    with pytest.raises(build.ImportRejected, match="CTR-P-AFVJ"):
        build.import_rom(rom, data)
    assert not data.exists()


def test_import_rejects_not_a_rom(tmp_path):
    rom = tmp_path / "x.3ds"
    rom.write_bytes(bytes(0x400))
    data = tmp_path / "data"
    with pytest.raises(build.ImportRejected, match="unsupported dump format"):
        build.import_rom(rom, data)
    assert not data.exists()


def test_import_accepts_then_replaces(tmp_path, monkeypatch):
    def fake_extract(rom, out):
        out = Path(out)
        (out / "exefs").mkdir(parents=True, exist_ok=True)
        (out / "exheader.json").write_text("{}")
        (out / "exefs" / "code.bin").write_bytes(b"x")

    monkeypatch.setattr(build.extract, "extract", fake_extract)
    rom = tmp_path / "g.cia"
    rom.write_bytes(_cia(_ncch()))
    data = tmp_path / "data"
    (data / "assets").mkdir(parents=True)
    (data / "assets" / "old.txt").write_text("stale")
    build.import_rom(rom, data)
    assert (data / "assets" / "exheader.json").exists()
    assert not (data / "assets" / "old.txt").exists()


def test_progress_lines_are_json(capsys):
    build.emit("compile", 0.5, "funcs 3/6")
    build.emit("error", 1.0, "compile failed", log="/x/build.log")
    lines = [json.loads(line) for line in capsys.readouterr().out.splitlines() if line.strip()]
    assert all({"phase", "progress", "message"} <= set(obj) for obj in lines)
    assert lines[1]["log"] == "/x/build.log" and "log" not in lines[0]


def test_cache_key_changes_with_runtime_version():
    k1 = build.cache_key("ab" * 32, "0.2.0+aaa", "20261202")
    k2 = build.cache_key("ab" * 32, "0.2.0+bbb", "20261202")
    assert k1 != k2 and len(k1) == 64


@pytest.mark.parametrize(
    ("code_sha", "runtime_version", "toolchain_version"),
    [("cd" * 32, "0.2.0+aaa", "20261202"), ("ab" * 32, "0.2.0+aaa", "20261203")],
)
def test_cache_key_changes_with_code_and_toolchain(code_sha, runtime_version, toolchain_version):
    base = build.cache_key("ab" * 32, "0.2.0+aaa", "20261202")
    assert build.cache_key(code_sha, runtime_version, toolchain_version) != base


def test_cache_key_is_stable():
    args = ("ef" * 32, "0.2.0+aaa", "20261202")
    assert build.cache_key(*args) == build.cache_key(*args)


FAKE = Path(__file__).with_name("fake_toolchain.py")


def _fake_tool(monkeypatch, tmp_path):
    log = tmp_path / "argv.jsonl"
    monkeypatch.setenv("FAKE_LOG", str(log))
    return log


def test_build_paths_with_spaces_and_unicode(tmp_path, monkeypatch):
    log = _fake_tool(monkeypatch, tmp_path)
    src = tmp_path / "my src" / "ünï" / "funcs_000.c"
    src.parent.mkdir(parents=True)
    src.write_bytes(b"int x;")
    out = tmp_path / "obj dir ü"
    build.compile_all([src], [sys.executable, "-I", str(FAKE)], ["-O2"], out, 1, tmp_path / "build.log")
    argv = [json.loads(line) for line in log.read_text().splitlines() if line.strip()]
    assert len(argv) == 1 and str(src) in argv[0] and str(out / "funcs_000.o") in argv[0]
    assert argv[0].index("-c") < argv[0].index(str(src))
    assert (out / "funcs_000.o").exists()


def test_failed_compile_raises_with_phase_and_log(tmp_path, monkeypatch):
    _fake_tool(monkeypatch, tmp_path)
    monkeypatch.setenv("FAKE_FAIL", "bad_unit")
    src = tmp_path / "bad_unit.c"
    with pytest.raises(build.BuildError) as ei:
        build.compile_all([src], [sys.executable, "-I", str(FAKE)], [], tmp_path / "o", 1, tmp_path / "build.log")
    assert ei.value.phase == "compile" and ei.value.log == tmp_path / "build.log"
    assert "bad_unit.c" in str(ei.value)
    assert "fake failure" in (tmp_path / "build.log").read_text()
    assert not (tmp_path / "o" / "bad_unit.o").exists()


def test_tool_argv_appends_exe_on_windows(tmp_path, monkeypatch):
    monkeypatch.setattr(build.os, "name", "nt")
    argv = build.tool_argv(tmp_path, "clang")
    assert Path(argv[0]).name == "clang.exe"
    assert argv[0].endswith(str(Path("bin") / "clang.exe"))


def _make_data(root: Path) -> Path:
    (root / "assets" / "exefs").mkdir(parents=True, exist_ok=True)
    (root / "assets" / "exefs" / "code.bin").write_bytes(b"\x00" * 16)
    (root / "assets" / "exheader.json").write_text("{}")
    return root


def _make_sdk(root: Path) -> Path:
    (root / "lib").mkdir(parents=True, exist_ok=True)
    (root / "include" / "fabstyle").mkdir(parents=True, exist_ok=True)
    (root / "lib" / "libx.a").write_bytes(b"lib")
    (root / "include" / "fabstyle" / "x.h").write_text("// x")
    (root / "build.json").write_text(json.dumps({
        "cc": "clang",
        "c_flags": ["-O2"],
        "defines": ["FAB=1"],
        "include_dirs": ["include"],
        "libs": ["-Wl,--start-group", "lib/libx.a", "-Wl,--end-group"],
        "link_flags": ["-static"],
        "runtime_version": "0.2.0+abc",
        "toolchain_version": "20261202",
    }))
    return root


def _wire(monkeypatch, tmp_path, fail=None):
    monkeypatch.setenv("FAKE_LOG", str(tmp_path / "argv.jsonl"))
    if fail:
        monkeypatch.setenv("FAKE_FAIL", fail)
    monkeypatch.setattr(build, "tool_argv",
                        lambda toolchain, cc: [sys.executable, "-I", str(FAKE)])
    monkeypatch.setattr(build, "build_variant",
                        lambda name, assets, mods: b"\x01" * 0x20)

    def fake_generate(code_path, gen_dir, log):
        gen_dir.mkdir(parents=True, exist_ok=True)
        (gen_dir / "funcs_000.c").write_text("int a;")
        (gen_dir / "func_table.c").write_text("int a;")
        return 0

    monkeypatch.setattr(build, "generate_c", fake_generate)
    return tmp_path / "argv.jsonl"


def _run(capsys, *args):
    rc = build.main(list(args))
    lines = [json.loads(l) for l in capsys.readouterr().out.splitlines() if l.strip()]
    return rc, lines


def test_jp_build_then_cache_hit(tmp_path, monkeypatch, capsys):
    data = _make_data(tmp_path / "d")
    sdk = _make_sdk(tmp_path / "sdk")
    log = _wire(monkeypatch, tmp_path)
    args = ("game", "--variant", "jp", "--data", str(data),
            "--sdk", str(sdk), "--toolchain", str(tmp_path))
    rc, lines = _run(capsys, *args)
    assert rc == 0 and lines[-1]["phase"] == "done"
    manifest = json.loads((data / "cache" / "jp" / "manifest.json").read_text())
    assert len(manifest["cache_key"]) == 64
    assert (data / "cache" / "jp" / "FabStyleGame.exe").exists()
    first = sum(1 for _ in log.open()) if log.exists() else 0
    rc, lines = _run(capsys, *args)
    assert rc == 0 and lines[-1]["phase"] == "done"
    assert (sum(1 for _ in log.open()) if log.exists() else 0) == first


def test_failed_compile_leaves_no_manifest(tmp_path, monkeypatch, capsys):
    data = _make_data(tmp_path / "d")
    sdk = _make_sdk(tmp_path / "sdk")
    _wire(monkeypatch, tmp_path, fail="funcs_000")
    rc, lines = _run(capsys, "game", "--variant", "jp", "--data", str(data),
                     "--sdk", str(sdk), "--toolchain", str(tmp_path))
    assert rc != 0
    last = lines[-1]
    assert last["phase"] == "error"
    assert last["failed_phase"] == "compile" and "log" in last
    assert Path(last["log"]).exists()
    assert not (data / "cache" / "jp" / "manifest.json").exists()


# --- SDK section -----------------------------------------------------------


def _sdk_with_lib(root: Path, content: bytes = b"lib") -> Path:
    (root / "lib").mkdir(parents=True, exist_ok=True)
    (root / "include" / "fabstyle").mkdir(parents=True, exist_ok=True)
    (root / "lib" / "libx.a").write_bytes(content)
    (root / "include" / "fabstyle" / "x.h").write_text("// x", encoding="utf-8")
    return root


def _versions(root: Path) -> Path:
    path = root / "versions.json"
    path.write_text(
        json.dumps(
            {
                "artifacts": [
                    {"name": "sdl3", "version": "3.4.22"},
                    {"name": "llvm-mingw", "version": "20261202"},
                ]
            }
        ),
        encoding="utf-8",
    )
    return path


def test_build_json_contract_fields(tmp_path):
    sdk_dir = _sdk_with_lib(tmp_path / "sdk")
    d = sdk.write_build_json(
        sdk_dir,
        cc="clang",
        c_flags=["--target=x86_64-w64-windows-gnu", "-O2"],
        defines=[],
        include_dirs=["include"],
        libs=["-Wl,--start-group", "lib/libx.a", "-Wl,--end-group"],
        link_flags=["-static"],
        project_version="0.2.0",
        versions_json=_versions(tmp_path),
    )
    on_disk = json.loads((sdk_dir / "build.json").read_text(encoding="utf-8"))
    assert set(on_disk) == {
        "cc", "c_flags", "defines", "include_dirs", "libs",
        "link_flags", "runtime_version", "toolchain_version",
    }
    assert on_disk == d
    assert on_disk["toolchain_version"] == "20261202"
    assert on_disk["runtime_version"].startswith("0.2.0+")
    assert len(on_disk["runtime_version"]) == len("0.2.0+") + 12


def test_runtime_version_changes_with_libs(tmp_path):
    a = sdk.runtime_version(_sdk_with_lib(tmp_path / "a", b"one"), "0.2.0")
    b = sdk.runtime_version(_sdk_with_lib(tmp_path / "b", b"two"), "0.2.0")
    assert a != b


def test_toolchain_version_reads_llvm_mingw(tmp_path):
    assert sdk.toolchain_version(_versions(tmp_path)) == "20261202"


def test_cli_writes_build_json(tmp_path):
    sdk_dir = _sdk_with_lib(tmp_path / "sdk")
    rc = sdk.main([
        str(sdk_dir), "--cc", "clang", "--project-version", "0.2.0",
        "--versions", str(_versions(tmp_path)), "--c-flag=-O2",
        "--include-dir", "include", "--lib", "lib/libx.a", "--link-flag=-static",
    ])
    assert rc == 0
    data = json.loads((sdk_dir / "build.json").read_text(encoding="utf-8"))
    assert data["c_flags"] == ["-O2"]
    assert data["libs"] == ["lib/libx.a"]
    assert data["link_flags"] == ["-static"]


def test_game_build_jp_real(tmp_path, capsys, romfs_cache_root):
    rom = REPO / "FabStyle (Japan).3ds"
    toolchain = REPO / "third_party" / "llvm-mingw"
    sdk_dir = REPO / "build" / "win-mingw" / "sdk"
    if not rom.exists():
        pytest.skip(f"missing ROM: {rom}")
    if not (toolchain / "bin" / "clang.exe").exists():
        pytest.skip(f"missing toolchain clang.exe under {toolchain}")
    if not (sdk_dir / "build.json").exists():
        pytest.skip(f"no SDK at {sdk_dir}: run cmake --build build/win-mingw --target fab_sdk")

    data = tmp_path / "data"
    build.import_rom(rom, data)
    rc = build.main(["game", "--variant", "jp", "--data", str(data),
                     "--sdk", str(sdk_dir), "--toolchain", str(toolchain)])
    assert rc == 0, capsys.readouterr().out[-2000:]

    exe = data / "cache" / "jp" / "FabStyleGame.exe"
    assert exe.exists()
    proc = subprocess.run([str(exe), "--headless", "--assets", str(data / "assets"), "--strict", "--frames", "120",
                           "--cache", str(romfs_cache_root / "import_jp")],
                          capture_output=True, text=True, timeout=300, cwd=str(REPO))
    combined = proc.stdout + proc.stderr
    assert proc.returncode == 0, combined[-2000:]
    assert M2_LINE.search(proc.stdout), proc.stdout[-2000:]
    assert "GUEST FAULT" not in combined


def test_game_build_en_real(tmp_path, capsys, romfs_cache_root):
    rom = REPO / "FabStyle (Japan).3ds"
    toolchain = REPO / "third_party" / "llvm-mingw"
    sdk_dir = REPO / "build" / "win-mingw" / "sdk"
    release = REPO / "patch" / "FabStyle-English-v0.9.5-beta"

    if not rom.exists():
        pytest.skip(f"missing ROM: {rom}")
    if not (toolchain / "bin" / "clang.exe").exists():
        pytest.skip(f"missing toolchain clang: {toolchain / 'bin' / 'clang.exe'}")
    if not (sdk_dir / "build.json").exists():
        pytest.skip(f"missing SDK build.json: {sdk_dir / 'build.json'}")
    if not release.is_dir():
        pytest.skip(f"missing release folder: {release}")

    data = tmp_path / "data"
    build.import_rom(rom, data)
    rc = build.main(["patch", "--data", str(data), "--from", str(release)])
    assert rc == 0

    rc = build.main([
        "game",
        "--variant", "en",
        "--data", str(data),
        "--sdk", str(sdk_dir),
        "--toolchain", str(toolchain),
    ])
    assert rc == 0, capsys.readouterr().out[-2000:]

    exe = data / "cache" / "en" / "FabStyleGame.exe"
    assert exe.exists()

    proc = subprocess.run(
        [str(exe), "--headless", "--assets", str(data / "assets"), "--strict", "--frames", "120",
         "--cache", str(romfs_cache_root / "import_en")],
        capture_output=True,
        text=True,
        timeout=300,
        cwd=str(REPO),
    )
    combined = proc.stdout + proc.stderr
    assert proc.returncode == 0, combined[-2000:]
    assert M2_LINE.search(proc.stdout), proc.stdout[-2000:]
    assert "GUEST FAULT" not in combined


def test_import_missing_rom_error_line(tmp_path, capsys):
    rc, lines = _run(
        capsys,
        "import",
        "--rom", str(tmp_path / "missing.3ds"),
        "--data", str(tmp_path / "data"),
    )
    assert rc == 1
    last = lines[-1]
    assert last["phase"] == "error"
    assert last["failed_phase"] == "import"
    assert not (tmp_path / "data").exists()


def test_invalid_build_json_error_line(tmp_path, monkeypatch, capsys):
    data = _make_data(tmp_path / "d")
    sdk = _make_sdk(tmp_path / "sdk")
    _wire(monkeypatch, tmp_path)
    (sdk / "build.json").write_text("{not json", encoding="utf-8")

    rc, lines = _run(
        capsys,
        "game", "--variant", "jp",
        "--data", str(data), "--sdk", str(sdk),
        "--toolchain", str(tmp_path),
    )
    assert rc == 1
    assert lines[-1]["failed_phase"] == "sdk"
    assert not (data / "cache" / "jp" / "manifest.json").exists()


def test_missing_compiler_error_line(tmp_path, monkeypatch, capsys):
    data = _make_data(tmp_path / "d")
    sdk = _make_sdk(tmp_path / "sdk")
    _wire(monkeypatch, tmp_path)
    monkeypatch.setattr(
        build, "tool_argv", lambda toolchain, cc: [str(tmp_path / "nope" / "clang.exe")]
    )

    rc, lines = _run(
        capsys,
        "game", "--variant", "jp",
        "--data", str(data), "--sdk", str(sdk),
        "--toolchain", str(tmp_path),
    )
    assert rc == 1
    last = lines[-1]
    assert last["failed_phase"] == "compile"
    assert Path(last["log"]).exists()
    assert not (data / "cache" / "jp" / "manifest.json").exists()


def test_recomp_exception_is_reported(tmp_path, monkeypatch, capsys):
    data = _make_data(tmp_path / "d")
    sdk = _make_sdk(tmp_path / "sdk")
    _wire(monkeypatch, tmp_path)

    def boom(code_path, gen_dir, log):
        raise RuntimeError("boom")

    monkeypatch.setattr(build, "generate_c", boom)

    rc, lines = _run(
        capsys,
        "game", "--variant", "jp",
        "--data", str(data), "--sdk", str(sdk),
        "--toolchain", str(tmp_path),
    )
    assert rc == 1
    last = lines[-1]
    assert last["failed_phase"] == "recomp"
    assert "boom" in last["message"]
    assert not (data / "cache" / "jp" / "manifest.json").exists()


def test_error_output_is_ascii_through_pipe(tmp_path):
    missing = tmp_path / "日本" / "missing.3ds"
    data = tmp_path / "データ"
    proc = subprocess.run(
        [sys.executable, "-I", "-m", "fabstyle_tools.build", "import",
         "--rom", str(missing), "--data", str(data)],
        capture_output=True, cwd=str(REPO / "tools"),
    )
    assert proc.returncode == 1
    assert proc.stdout.isascii()
    lines = [json.loads(l) for l in proc.stdout.decode("ascii").splitlines() if l.strip()]
    last = lines[-1]
    assert last["failed_phase"] == "import"
    assert "日本" in last["message"]


def test_en_without_patch_fails_in_patch_phase(tmp_path, monkeypatch, capsys):
    data = _make_data(tmp_path / "d")
    sdk = _make_sdk(tmp_path / "sdk")
    _wire(monkeypatch, tmp_path)

    rc, lines = _run(
        capsys,
        "game", "--variant", "en",
        "--data", str(data), "--sdk", str(sdk),
        "--toolchain", str(tmp_path),
    )
    assert rc == 1
    last = lines[-1]
    assert last["failed_phase"] == "patch"
    assert "English patch is missing" in last["message"]


def test_cancel_terminates_running_compiles(tmp_path, monkeypatch):
    _fake_tool(monkeypatch, tmp_path)
    monkeypatch.setenv("FAKE_SLEEP", "30")
    srcs = [tmp_path / f"u{i}.c" for i in range(4)]
    for s in srcs:
        s.write_bytes(b"int a;")
    result = {}

    def worker():
        try:
            build.compile_all(srcs, [sys.executable, "-I", str(FAKE)], [], tmp_path / "obj",
                              2, tmp_path / "build.log")
        except build.BuildError as e:
            result["err"] = e

    t = threading.Thread(target=worker)
    t.start()
    time.sleep(1.0)
    build.cancel_all()
    t.join(timeout=20)
    assert not t.is_alive()
    err = result.get("err")
    assert isinstance(err, build.BuildError) and err.phase == "compile"
    assert not any((tmp_path / "obj" / f"u{i}.o").exists() for i in range(4))


def test_game_copies_variant_code_next_to_exe(tmp_path, monkeypatch, capsys):
    data = _make_data(tmp_path / "d")
    sdk = _make_sdk(tmp_path / "sdk")
    _wire(monkeypatch, tmp_path)
    rc, lines = _run(capsys, "game", "--variant", "jp", "--data", str(data),
                     "--sdk", str(sdk), "--toolchain", str(tmp_path))
    assert rc == 0
    assert (data / "cache" / "jp" / "code.bin").read_bytes() == b"\x01" * 0x20


def test_cache_key_changes_with_build_json_flags(tmp_path, monkeypatch, capsys):
    data = _make_data(tmp_path / "d")
    sdk = _make_sdk(tmp_path / "sdk")
    log = _wire(monkeypatch, tmp_path)
    args = ("game", "--variant", "jp", "--data", str(data), "--sdk", str(sdk),
            "--toolchain", str(tmp_path))
    rc, _ = _run(capsys, *args)
    assert rc == 0
    k1 = json.loads((data / "cache" / "jp" / "manifest.json").read_text())["cache_key"]
    n1 = len(log.read_text().splitlines())
    bj = json.loads((sdk / "build.json").read_text())
    bj["c_flags"] = ["-O1"]
    (sdk / "build.json").write_text(json.dumps(bj))
    rc, _ = _run(capsys, *args)
    assert rc == 0
    k2 = json.loads((data / "cache" / "jp" / "manifest.json").read_text())["cache_key"]
    assert k1 != k2
    assert len(log.read_text().splitlines()) > n1


def test_keyboard_interrupt_emits_error_and_cancels(tmp_path, monkeypatch, capsys):
    data = _make_data(tmp_path / "d")
    sdk = _make_sdk(tmp_path / "sdk")
    _wire(monkeypatch, tmp_path)
    called = []
    monkeypatch.setattr(build, "cancel_all", lambda: called.append(True))

    def interrupted(*a, **k):
        raise KeyboardInterrupt

    monkeypatch.setattr(build, "run_game", interrupted)
    rc, lines = _run(capsys, "game", "--variant", "jp", "--data", str(data),
                     "--sdk", str(sdk), "--toolchain", str(tmp_path))
    assert rc == 1
    assert called
    last = lines[-1]
    assert last["phase"] == "error" and "cancel" in last["message"]
    assert "failed_phase" in last
    assert not (data / "cache" / "jp" / "manifest.json").exists()


def test_cancel_signals_includes_sigbreak_when_present(monkeypatch):
    monkeypatch.setattr(build.signal, "SIGBREAK", 21, raising=False)
    signals = build.cancel_signals()
    assert build.signal.SIGTERM in signals
    assert 21 in signals

    monkeypatch.delattr(build.signal, "SIGBREAK", raising=False)
    assert 21 not in build.cancel_signals()


def test_watch_stdin_eof_calls_handler_once_at_eof(tmp_path):
    calls = []
    rfd, wfd = os.pipe()
    os.write(wfd, b"abc\ndef")
    os.close(wfd)
    build.watch_stdin_eof(rfd, lambda: calls.append(1))
    assert calls == [1]
    os.close(rfd)


def test_successful_build_with_stdin_kept_open_exits_zero(tmp_path):
    for i in range(5):
        data = tmp_path / f"d{i}"
        child = f"""import os, sys
from fabstyle_tools import build
def ok_game(variant, data, sdk, toolchain, jobs):
    build.emit("done", 1.0, "done for test")
    return 0
build.run_game = ok_game
rc = build.main(["game", "--variant", "jp", "--data", {str(data)!r}, "--sdk", "x", "--toolchain", "y", "--cancel-on-stdin-eof"])
sys.stdout.flush()
os._exit(rc) if build._HARD_EXIT else sys.exit(rc)
"""
        proc = subprocess.Popen(
            [sys.executable, "-I", "-c", child], stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, cwd=str(tmp_path))
        try:
            rc = proc.wait(timeout=60)
            out = proc.stdout.read()
            err = proc.stderr.read()
            assert rc == 0, f"child exited {rc}:\n{err}"
            lines = [json.loads(l) for l in out.splitlines() if l.strip()]
            assert lines[-1]["phase"] == "done", f"no done phase:\n{err}"
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait(timeout=10)
            try:
                proc.stdin.close()
            except Exception:
                pass


def test_stdin_eof_cancels_build_with_error_and_no_manifest(tmp_path, monkeypatch):
    import os

    data_dir = tmp_path / "data"
    data_dir.mkdir(parents=True, exist_ok=True)
    fake_path = str(FAKE)
    child = f'''
import sys
from pathlib import Path
from fabstyle_tools import build
def slow_game(variant, data, sdk, toolchain, jobs):
    build.emit("compile", 0.0, "compiling")
    srcs = [Path(data) / f"u{{i}}.c" for i in range(2)]
    for s in srcs:
        s.write_bytes(b"int a;")
    build.compile_all(srcs, [sys.executable, "-I", {fake_path!r}], [], Path(data) / "obj", 2, Path(data) / "build.log")
    return 0
build.run_game = slow_game
sys.exit(build.main(["game", "--variant", "jp", "--data", {str(data_dir)!r}, "--sdk", "x", "--toolchain", "y", "--cancel-on-stdin-eof"]))
'''
    env = dict(os.environ)
    env["FAKE_SLEEP"] = "30"
    proc = subprocess.Popen(
        [sys.executable, "-I", "-c", child], stdin=subprocess.PIPE,
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
        env=env, cwd=str(tmp_path),
    )
    prior, deadline = [], time.time() + 30
    try:
        while True:
            if time.time() > deadline:
                pytest.fail("timed out waiting for compile phase")
            line = proc.stdout.readline()
            if not line:
                pytest.fail(f"child exited before emitting compile: {proc.stderr.read()}")
            prior.append(line)
            if json.loads(line).get("phase") == "compile":
                break
        proc.stdin.close()
        rc = proc.wait(timeout=30)
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait(timeout=10)
    lines = [json.loads(l) for l in ("".join(prior) + proc.stdout.read()).splitlines() if l.strip()]
    assert rc == 130
    last = lines[-1]
    assert last["phase"] == "error"
    assert "closed stdin" in last["message"]
    assert not (data_dir / "cache" / "jp" / "manifest.json").exists()


def test_cancel_mid_download_leaves_no_partial_files(tmp_path):
    data = tmp_path / "data"

    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def do_GET(self):
            self.send_response(200)
            self.send_header("Content-Length", "337809216")
            self.end_headers()
            try:
                self.wfile.write(b"x" * 65536)
                self.wfile.flush()
                time.sleep(60)
            except Exception:
                pass

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    port = server.server_address[1]
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    child = (
        "import sys\nfrom pathlib import Path\n"
        "from fabstyle_tools import build, patch\n"
        f'patch.RELEASE_URL = "http://127.0.0.1:{port}/release.zip"\n'
        f'sys.exit(build.main(["patch", "--data", {str(data)!r}, "--download", "--cancel-on-stdin-eof"]))\n'
    )
    proc = subprocess.Popen(
        [sys.executable, "-I", "-c", child], stdin=subprocess.PIPE,
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, cwd=str(tmp_path))
    part = data / "mods" / ".download.part"
    try:
        deadline = time.time() + 30
        while time.time() < deadline and not (part.exists() and part.stat().st_size > 0):
            if proc.poll() is not None:
                break
            time.sleep(0.1)
        assert part.exists() and part.stat().st_size > 0, "download never started"
        proc.stdin.close()
        try:
            rc = proc.wait(timeout=30)
        except subprocess.TimeoutExpired:
            pytest.fail("child did not exit after cancel")
        assert rc == 130
        assert not part.exists(), "partial download left behind"
        assert not (data / "mods" / ".staging").exists()
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait(timeout=10)
        server.shutdown()
        server.server_close()
        thread.join(timeout=5)


def test_cache_hit_requires_code_bin(tmp_path, monkeypatch, capsys):
    data = _make_data(tmp_path / "d")
    sdk = _make_sdk(tmp_path / "sdk")
    _wire(monkeypatch, tmp_path)
    args = ("game", "--variant", "jp", "--data", str(data),
            "--sdk", str(sdk), "--toolchain", str(tmp_path))
    rc, _ = _run(capsys, *args)
    assert rc == 0
    (data / "cache" / "jp" / "code.bin").unlink()
    rc, lines = _run(capsys, *args)
    assert rc == 0
    assert lines[-1]["message"] != "up to date"
    assert (data / "cache" / "jp" / "code.bin").exists()


def test_dispatch_removes_stale_partial_download(tmp_path, monkeypatch, capsys):
    data = _make_data(tmp_path / "d")
    sdk = _make_sdk(tmp_path / "sdk")
    _wire(monkeypatch, tmp_path)
    mods = data / "mods"
    (mods / ".staging").mkdir(parents=True)
    (mods / ".download.part").write_bytes(b"partial")
    rc, _ = _run(capsys, "game", "--variant", "jp", "--data", str(data),
                 "--sdk", str(sdk), "--toolchain", str(tmp_path))
    assert rc == 0
    assert not (mods / ".download.part").exists()
    assert not (mods / ".staging").exists()


def test_write_variant_c_per_variant(tmp_path):
    from fabstyle_tools import build

    jp_dir = tmp_path / "gen_jp"
    en_dir = tmp_path / "gen_en"

    build.write_variant_c(jp_dir, "jp")
    assert (jp_dir / "variant.c").read_text(encoding="ascii") == "extern const int fab_game_variant_en = 0;\n"

    build.write_variant_c(en_dir, "en")
    assert (en_dir / "variant.c").read_text(encoding="ascii") == "extern const int fab_game_variant_en = 1;\n"

    with pytest.raises(ValueError):
        build.write_variant_c(tmp_path / "x", "xx")
