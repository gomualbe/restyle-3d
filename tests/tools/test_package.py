"""Tests for scripts/package.py (release zip assembly) and scripts/check_package.py (data-leak guard)."""
import importlib.util
import json
import subprocess
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]


def load_script(name: str):
    modname = f"_fab_scripts_{name}"
    spec = importlib.util.spec_from_file_location(modname, REPO / "scripts" / f"{name}.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules[modname] = mod
    spec.loader.exec_module(mod)
    return mod


def load_check():
    return load_script("check_package")


def load_package():
    return load_script("package")


def make_tree(root: Path, files: dict[str, bytes]) -> Path:
    """Create ``files`` (relative posix path -> content) under ``root``.

    Parent directories are created as needed; existing content is left alone.
    Returns ``root`` so the call can be used inline.
    """
    root = Path(root)
    for rel, data in files.items():
        parts = [p for p in Path(rel).parts if p not in ("", ".")]
        target = root.joinpath(*parts)
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
    return root


def test_check_flags_planted_rom_and_ips(tmp_path, capsys):
    pkg = make_tree(tmp_path / "pkg", {
        "sdk/build.json": b"{}",
        "game/Planted.ips": b"IPS",
        "game/dump.dat": b"\x00" * 0x100 + b"NCCH" + b"\x00" * 64,
        "game/romfs/readme.txt": b"x",
        "game/title.3ds": b"x",
        "toolchain/bin/keep.bin": b"x",
    })

    rc = load_check().main([str(pkg), "--repo-root", str(tmp_path / "empty")])
    out = capsys.readouterr().out

    assert rc == 1, f"expected exit code 1, got {rc}; stdout was:\n{out}"

    for offender in ("Planted.ips", "dump.dat", "romfs", "title.3ds"):
        assert offender in out, f"{offender!r} missing from output:\n{out}"

    lines = [ln.strip() for ln in out.splitlines() if ln.strip()]
    joined = "\n".join(lines)

    assert "keep.bin" not in joined, (
        f"toolchain/ should be exempt from extension checks, but keep.bin was flagged:\n{out}"
    )
    assert "build.json" not in joined, (
        f"sdk/build.json should not be reported as an offender:\n{out}"
    )

    # one line per offender: the four planted files only
    assert len(lines) == 4, f"expected exactly 4 offender lines, got {len(lines)}:\n{out}"


def test_check_passes_clean_tree(tmp_path, capsys):
    import zipfile

    pkg = make_tree(
        tmp_path / "pkg",
        {
            "sdk/build.json": b"{}",
            "sdk/include/fabstyle/core.h": b"#pragma once\n",
            "sdk/lib/libx.a": b"!<arch>\n",
            "python/python.exe": b"MZ",
            "toolchain/bin/clang.exe": b"MZ",
        },
    )

    rc = load_check().main([str(pkg), "--repo-root", str(tmp_path / "empty")])
    assert rc == 0
    captured = capsys.readouterr()
    assert captured.out == ""

    zip_path = tmp_path / "clean.zip"
    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for path in sorted(pkg.rglob("*")):
            if path.is_file():
                arcname = "FabStyle-1/" + path.relative_to(pkg).as_posix()
                zf.write(path, arcname)

    assert load_check().main([str(zip_path), "--repo-root", str(tmp_path / "empty")]) == 0


def test_check_flags_hash_match_and_zip_members(tmp_path, capsys):
    import zipfile

    repo = tmp_path / "repo"
    blob = bytes(range(256)) * 4200  # ~1.07 MiB, over the 1 MiB threshold
    make_tree(repo, {"mods/blob.bin": blob})

    pkg = make_tree(tmp_path / "pkg", {
        "sdk/lib/copy.dat": blob,
        "sdk/lib/other.dat": blob[:-1] + b"\x01",
    })

    rc = load_check().main([str(pkg), "--repo-root", str(repo)])
    out = capsys.readouterr().out
    assert rc == 1
    assert "copy.dat" in out
    assert "other.dat" not in out

    zip_path = tmp_path / "hash.zip"
    with zipfile.ZipFile(zip_path, "w") as zf:
        for path in sorted(pkg.rglob("*")):
            if path.is_file():
                zf.write(path, arcname="FabStyle-1/" + path.relative_to(pkg).as_posix())

    rc = load_check().main([str(zip_path), "--repo-root", str(repo)])
    out = capsys.readouterr().out
    assert rc == 1
    assert "copy.dat" in out


def test_package_layout_and_notices(tmp_path):
    import zipfile

    build = make_tree(
        tmp_path / "build",
        {
            "FabStyle.exe": b"MZ",
            "sdk/build.json": b"{}",
            "sdk/include/fabstyle/core.h": b"//h",
            "sdk/lib/libfab.a": b"!<arch>\n",
        },
    )

    tp = make_tree(
        tmp_path / "tp",
        {
            "llvm-mingw/LICENSE.TXT": b"LLVM LICENSE TEXT",
            "llvm-mingw/bin/clang.exe": b"MZ",
            "llvm-mingw/bin/ld.lld.exe": b"MZ",
            "llvm-mingw/bin/lldb.exe": b"MZ",
            "llvm-mingw/include/stdio.h": b"//s",
            "llvm-mingw/lib/clang/23/include/x.h": b"//x",
            "llvm-mingw/lib/clang/23/lib/windows/libclang_rt.builtins-x86_64.a": b"ar",
            "llvm-mingw/lib/clang/23/lib/windows/libclang_rt.asan-x86_64.a": b"ar",
            "llvm-mingw/x86_64-w64-mingw32/lib/libc++.a": b"ar",
            "llvm-mingw/x86_64-w64-mingw32/share/mingw32/COPYING.MinGW-w64-runtime.txt": b"RUNTIME LICENSE",
            "llvm-mingw/x86_64-w64-mingw32/share/mingw32/COPYING.winpthreads.txt": b"PTHREADS LICENSE",
            "llvm-mingw/x86_64-w64-mingw32/share/mingw32/COPYING.MinGW-w64.txt": b"MINGW LICENSE",
            "cpython-embed/python.exe": b"MZ",
            "cpython-embed/python313.zip": b"zip",
            "cpython-embed/python313._pth": b"python313.zip\n.\n#import site\n",
            "cpython-embed/LICENSE.txt": b"PSF LICENSE",
            "capstone/capstone/__init__.py": b"x = 1\n",
            "capstone/capstone-5.0.9.dist-info/LICENSE.TXT": b"BSD3 LICENSE TEXT",
            "sdl3/LICENSE.txt": b"ZLIB LICENSE",
            "imgui/LICENSE.txt": b"MIT LICENSE",
        },
    )

    tools = make_tree(
        tmp_path / "tools",
        {
            "fabstyle_tools/__init__.py": b"",
            "fabstyle_tools/build.py": b"x=1\n",
            "fabstyle_tools/__pycache__/build.cpython-313.pyc": b"x",
        },
    )

    def artifact(name, version, license_id, license_file):
        return {
            "name": name,
            "version": version,
            "url": f"https://example.invalid/{name}-{version}.zip",
            "sha256": "0" * 64,
            "license": license_id,
            "license_file": license_file,
        }

    versions = tmp_path / "versions.json"
    versions.write_text(
        json.dumps(
            {
                "artifacts": [
                    artifact("llvm-mingw", "20261202", "Apache-2.0 WITH LLVM-exception", "LICENSE.TXT"),
                    artifact("cpython-embed", "3.13.17", "PSF-2.0", "LICENSE.txt"),
                    artifact("capstone", "5.0.9", "BSD-3-Clause", "capstone-5.0.9.dist-info/LICENSE.TXT"),
                    artifact("sdl3", "3.4.22", "Zlib", "LICENSE.txt"),
                    artifact("imgui", "1.93.1", "MIT", "LICENSE.txt"),
                ]
            },
            indent=2,
        ),
        encoding="utf-8",
    )

    license = tmp_path / "LICENSE"
    license.write_text("FabStyle proprietary license text\n", encoding="utf-8")
    readme = tmp_path / "README.txt"
    readme.write_text("FabStyle 1.2.3 for Windows x64.\n", encoding="utf-8")

    src = load_package().Sources(
        third_party=tp,
        tools=tools / "fabstyle_tools",
        versions=versions,
        license=license,
        readme=readme,
    )

    pkg = load_package().assemble(build, tmp_path / "out", "1.2.3", src)

    assert pkg == tmp_path / "out" / "FabStyle-1.2.3-windows-x64"

    for rel in (
        "FabStyle.exe",
        "README.txt",
        "LICENSE.txt",
        "THIRD_PARTY_NOTICES.txt",
        "sdk/build.json",
        "sdk/include/fabstyle/core.h",
        "sdk/lib/libfab.a",
        "toolchain/bin/clang.exe",
        "toolchain/lib/clang/23/lib/windows/libclang_rt.builtins-x86_64.a",
        "python/python.exe",
        "python/python313._pth",
        "python/fabstyle_tools/build.py",
        "python/capstone/__init__.py",
    ):
        assert (pkg / rel).is_file(), f"missing {rel}"

    for rel in ("toolchain/bin/lldb.exe", "toolchain/lib/clang/23/lib/windows/libclang_rt.asan-x86_64.a"):
        assert not (pkg / rel).exists(), f"unexpected {rel}"

    assert not (pkg / "python" / "fabstyle_tools" / "__pycache__").exists(), "__pycache__ leaked into package"

    zip_path = tmp_path / "out" / "FabStyle-1.2.3-windows-x64.zip"
    assert zip_path.is_file()
    with zipfile.ZipFile(zip_path) as zf:
        names = set(zf.namelist())
    assert any(n.endswith("FabStyle.exe") for n in names), names

    notices = (pkg / "THIRD_PARTY_NOTICES.txt").read_text(encoding="utf-8")
    for name, ident in (
        ("llvm-mingw", "Apache-2.0 WITH LLVM-exception"),
        ("cpython-embed", "PSF-2.0"),
        ("capstone", "BSD-3-Clause"),
        ("sdl3", "Zlib"),
        ("imgui", "MIT"),
    ):
        assert name in notices, f"missing component {name}"
        assert ident in notices, f"missing license identifier for {name}: {ident}"

    for text in (
        "RUNTIME LICENSE",
        "PTHREADS LICENSE",
        "MINGW LICENSE",
        "BSD3 LICENSE TEXT",
        "LLVM LICENSE TEXT",
        "ZLIB LICENSE",
        "MIT LICENSE",
    ):
        assert text in notices, f"missing license text: {text}"


def test_prune_toolchain_keeps_only_needed(tmp_path):
    src = make_tree(tmp_path / "llvm", {"bin/clang.exe": b"MZ", "bin/clang-23.exe": b"MZ", "bin/clang++.exe": b"MZ", "bin/ld.lld.exe": b"MZ", "bin/libLLVM-23.dll": b"MZ", "bin/libclang-cpp.dll": b"MZ", "bin/libc++.dll": b"MZ", "bin/libunwind.dll": b"MZ", "bin/libwinpthread-1.dll": b"MZ", "bin/x86_64-w64-windows-gnu.cfg": b"-target x86_64-w64-mingw32", "bin/mingw32-common.cfg": b"-rtlib=compiler-rt", "bin/lldb.exe": b"MZ", "bin/clangd.exe": b"MZ", "bin/aarch64-w64-mingw32-clang.exe": b"MZ", "include/stdio.h": b"//", "include/c++/v1/vector": b"//", "lib/clang/23/include/x.h": b"//", "lib/clang/23/lib/windows/libclang_rt.builtins-x86_64.a": b"ar", "lib/clang/23/lib/windows/libclang_rt.asan-x86_64.a": b"ar", "lib/libear/x.py": b"x", "x86_64-w64-mingw32/lib/libc++.a": b"ar", "x86_64-w64-mingw32/share/mingw32/COPYING": b"c", "aarch64-w64-mingw32/lib/libc++.a": b"ar", "python/lib/x.py": b"x", "busybox/busybox.exe": b"MZ"})
    dst = tmp_path / "toolchain"

    load_package().prune_toolchain(src, dst)

    kept = [
        "bin/clang.exe",
        "bin/clang-23.exe",
        "bin/clang++.exe",
        "bin/ld.lld.exe",
        "bin/libLLVM-23.dll",
        "bin/libclang-cpp.dll",
        "bin/libc++.dll",
        "bin/libunwind.dll",
        "bin/libwinpthread-1.dll",
        "bin/x86_64-w64-windows-gnu.cfg",
        "bin/mingw32-common.cfg",
        "include/stdio.h",
        "include/c++/v1/vector",
        "lib/clang/23/include/x.h",
        "lib/clang/23/lib/windows/libclang_rt.builtins-x86_64.a",
        "x86_64-w64-mingw32/lib/libc++.a",
    ]
    for rel in kept:
        path = dst / rel
        assert path.is_file(), f"expected pruned toolchain to keep {rel}"

    dropped = [
        "bin/lldb.exe",
        "bin/clangd.exe",
        "bin/aarch64-w64-mingw32-clang.exe",
        "lib/clang/23/lib/windows/libclang_rt.asan-x86_64.a",
    ]
    for rel in dropped:
        assert not (dst / rel).exists(), f"expected pruned toolchain to drop {rel}"

    dropped_dirs = ["lib/libear", "aarch64-w64-mingw32", "python", "busybox", "x86_64-w64-mingw32/share"]
    for rel in dropped_dirs:
        assert not (dst / rel).exists(), f"expected pruned toolchain to drop {rel}"


def test_python_embed_can_import_tools(tmp_path):
    embed = REPO / "third_party" / "cpython-embed"
    capstone_pkg = REPO / "third_party" / "capstone" / "capstone"
    tools = REPO / "tools" / "fabstyle_tools"

    if not (embed / "python.exe").exists():
        pytest.skip("third_party/cpython-embed not fetched")

    dst = tmp_path / "python"
    load_package().assemble_python(embed, tools, capstone_pkg, dst)

    result = subprocess.run(
        [str(dst / "python.exe"), "-I", "-c",
         "import fabstyle_tools.build, capstone; print('ok')"],
        capture_output=True, text=True, timeout=120,
    )
    assert result.returncode == 0, result.stderr
    assert "ok" in result.stdout


def test_check_missing_path_exits_2(tmp_path, capsys):
    rc = load_check().main([str(tmp_path / "does-not-exist"), "--repo-root", str(tmp_path / "empty")])

    captured = capsys.readouterr()

    assert rc == 2
    assert "does-not-exist" in captured.err
    assert captured.out == ""


def test_check_unsupported_file_exits_2(tmp_path, capsys):
    target = tmp_path / "FabStyle.7z"
    target.write_bytes(b"7z\xbc\xaf\x27\x1c")

    rc = load_check().main([str(target), "--repo-root", str(tmp_path / "empty")])

    captured = capsys.readouterr()
    assert rc == 2
    assert "FabStyle.7z" in captured.err


def test_check_empty_dir_exits_2(tmp_path, capsys):
    empty = tmp_path / "empty_pkg"
    empty.mkdir()

    rc = load_check().main([str(empty), "--repo-root", str(tmp_path / "empty")])

    captured = capsys.readouterr()
    assert rc == 2
    assert "nothing to scan" in captured.err
