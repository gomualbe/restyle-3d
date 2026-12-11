import json
import re
import struct
import subprocess
import sys
from pathlib import Path

import pytest

from fabstyle_tools import build, sdk

REPO = Path(__file__).resolve().parents[2]
M1_LINE = re.compile(
    r"^SVC 0x21 at 0x00104B30 r0=0FFFFFE8 r1=00000000 r2=00000000 r3=00000000$", re.MULTILINE)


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


def test_en_without_patch_fails_in_patch_phase(tmp_path, monkeypatch, capsys):
    data = _make_data(tmp_path / "d")
    sdk = _make_sdk(tmp_path / "sdk")
    _wire(monkeypatch, tmp_path)
    rc, lines = _run(capsys, "game", "--variant", "en", "--data", str(data),
                     "--sdk", str(sdk), "--toolchain", str(tmp_path))
    assert rc != 0
    last = lines[-1]
    assert last["phase"] == "error"
    assert "patch" in last["message"] or "patch" in last["phase"]
    assert "English patch is missing" in last["message"]
    assert not (data / "cache" / "en" / "manifest.json").exists()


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
    assert "compile" in last["message"] and "log" in last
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


def test_game_build_jp_real(tmp_path, capsys):
    rom = REPO / "FabStyle (Japan).3ds"
    toolchain = REPO / "third_party" / "llvm-mingw"
    sdk_dir = REPO / "build" / "win-mingw" / "sdk"
    if not rom.exists():
        pytest.skip(f"missing ROM: {rom}")
    if not (toolchain / "bin" / "clang.exe").exists():
        pytest.skip(f"missing toolchain clang.exe under {toolchain}")
    if not (sdk_dir / "build.json").exists():
        pytest.skip(f"missing SDK build.json under {sdk_dir}")

    data = tmp_path / "data"
    build.import_rom(rom, data)
    rc = build.main(["game", "--variant", "jp", "--data", str(data),
                     "--sdk", str(sdk_dir), "--toolchain", str(toolchain)])
    assert rc == 0, capsys.readouterr().out[-2000:]

    exe = data / "cache" / "jp" / "FabStyleGame.exe"
    assert exe.exists()
    proc = subprocess.run([str(exe), "--headless", "--assets", str(data / "assets")],
                          capture_output=True, text=True, timeout=300, cwd=str(REPO))
    combined = proc.stdout + proc.stderr
    assert proc.returncode == 0, combined[-2000:]
    assert M1_LINE.search(proc.stdout), proc.stdout[-2000:]
    assert "GUEST FAULT" not in combined
