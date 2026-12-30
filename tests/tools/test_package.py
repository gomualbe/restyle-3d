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


def test_package_windows_layout(tmp_path):
    import zipfile

    pk = load_package()
    build = make_tree(tmp_path / "build", {"FabStyle.exe": b"MZ", "crates-notices.txt": b"zakuro 0.2.33 ZAKURO MIT"})
    tp = make_tree(
        tmp_path / "tp",
        {
            "mplus-rounded/MPLUSRounded1c-Medium.ttf": b"TTF",
            "mplus-rounded/OFL.txt": b"OFL TEXT",
            "cpython-embed/python.exe": b"MZ",
            "cpython-embed/LICENSE.txt": b"PSF",
            "capstone/capstone/__init__.py": b"",
            "capstone/LICENSE.TXT": b"BSD3",
            "llvm-mingw/x86_64-w64-mingw32/share/mingw32/COPYING.MinGW-w64-runtime.txt": b"X",
            "llvm-mingw/x86_64-w64-mingw32/share/mingw32/COPYING.winpthreads.txt": b"X",
            "llvm-mingw/x86_64-w64-mingw32/share/mingw32/COPYING.MinGW-w64.txt": b"X",
            "llvm-mingw/x86_64-w64-mingw32/lib/libkernel32.a": b"A",
            "llvm-mingw/i686-w64-mingw32/lib/libkernel32.a": b"A",
            "llvm-mingw/LICENSE.TXT": b"LLVM",
            "llvm-mingw/include/stdint.h": b"H",
            "llvm-mingw/include/mshtml.idl": b"IDL",
            "llvm-mingw/include/c++/v1/vector": b"H",
            "llvm-mingw/lib/clang/23/include/stddef.h": b"H",
            "llvm-mingw/lib/clang/23/lib/windows/libclang_rt.builtins-x86_64.a": b"A",
            "llvm-mingw/lib/clang/23/lib/windows/libclang_rt.builtins-i386.a": b"A",
            "llvm-mingw/lib/clang/23/lib/linux/libclang_rt.x.a": b"A",
            "llvm-mingw/bin/clangd.exe": b"MZ",
            **{f"llvm-mingw/bin/{n}": b"MZ" for n in pk.RECOMP_CC_BIN},
            "3dsrecomp/bin/3dsrecomp.exe": b"MZ",
            "3dsrecomp/LICENSE": b"RECOMP MIT",
        },
    )
    tools = make_tree(tmp_path / "tools", {"fabstyle_tools/__init__.py": b""})

    versions = tmp_path / "versions.json"
    versions.write_text(
        json.dumps(
            {
                "artifacts": [
                    {
                        "name": name,
                        "version": "1",
                        "url": "https://example.invalid/x.zip",
                        "sha256": "0" * 64,
                        "license": lic,
                        "license_file": lic_file,
                    }
                    for name, lic, lic_file in (
                        ("mplus-rounded", "OFL-1.1", "OFL.txt"),
                        ("cpython-embed", "PSF-2.0", "LICENSE.txt"),
                        ("capstone", "BSD-3-Clause", "LICENSE.TXT"),
                        ("3dsrecomp", "MIT", "LICENSE"),
                    )
                ]
            }
        ),
        encoding="utf-8",
    )

    license_file = tmp_path / "LICENSE"
    license_file.write_text("FabStyle license\n", encoding="utf-8")
    readme = tmp_path / "README.md"
    readme.write_text("# FabStyle\n", encoding="utf-8")
    manifest = tmp_path / "manifest.json"
    manifest.write_text(json.dumps({"version": "0.3.0"}), encoding="utf-8")
    tr = tmp_path / "tr" / "en"
    (tr / "msg").mkdir(parents=True)
    (tr / "msg" / "a.json").write_text("{}", encoding="utf-8")

    pkg = pk.assemble(
        build,
        tmp_path / "out",
        "0.3.0",
        pk.Sources(
            third_party=tp,
            tools=tools / "fabstyle_tools",
            versions=versions,
            license=license_file,
            readme=readme,
            manifest=manifest,
            translations=tr.parent,
        ),
    )

    assert pkg.name == "FabStyle-v0.3.0-Windows-x64"
    assert (pkg / "python/fabstyle_tools/translations/en/msg/a.json").exists()

    for rel in (
        "FabStyle.exe",
        "recomplauncher.json",
        "fonts/MPLUSRounded1c-Medium.ttf",
        "fonts/OFL.txt",
        "python/python.exe",
        "python/fabstyle_tools/__init__.py",
        "README.txt",
        "LICENSE.txt",
        "THIRD_PARTY_NOTICES.txt",
        "recomp/3dsrecomp.exe",
        "recomp/LICENSE-3dsrecomp.txt",
        "recomp/llvm-mingw/LICENSE.TXT",
        "recomp/llvm-mingw/bin/clang.exe",
        "recomp/llvm-mingw/bin/ld.lld.exe",
        "recomp/llvm-mingw/include/stdint.h",
        "recomp/llvm-mingw/lib/clang/23/include/stddef.h",
        "recomp/llvm-mingw/lib/clang/23/lib/windows/libclang_rt.builtins-x86_64.a",
        "recomp/llvm-mingw/x86_64-w64-mingw32/lib/libkernel32.a",
    ):
        assert (pkg / rel).exists(), rel

    for rel in ("toolchain", "sdk", "zakuro",
                "recomp/llvm-mingw/bin/clangd.exe",
                "recomp/llvm-mingw/i686-w64-mingw32",
                "recomp/llvm-mingw/include/c++",
                "recomp/llvm-mingw/include/mshtml.idl",
                "recomp/llvm-mingw/lib/clang/23/lib/linux",
                "recomp/llvm-mingw/lib/clang/23/lib/windows/libclang_rt.builtins-i386.a"):
        assert not (pkg / rel).exists(), rel

    notices = (pkg / "THIRD_PARTY_NOTICES.txt").read_text(encoding="utf-8")
    assert "ZAKURO MIT" in notices
    assert "RECOMP MIT" in notices
    assert "OFL TEXT" in notices
    assert "OFL-1.1" in notices

    with zipfile.ZipFile(tmp_path / "out" / "FabStyle-v0.3.0-Windows-x64.zip") as zf:
        names = set(zf.namelist())
    assert "recomplauncher.json" in names  # the spec puts the manifest at the zip top level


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


def test_zip_has_files_at_top_level(tmp_path):
    import zipfile

    src = tmp_path / "FabStyle-v1-Windows-x64"
    (src / "recomp").mkdir(parents=True)
    (src / "FabStyle.exe").write_bytes(b"MZ")
    (src / "recomp" / "3dsrecomp.exe").write_bytes(b"MZ")

    load_package().zip_tree(src, tmp_path / "p.zip")

    with zipfile.ZipFile(tmp_path / "p.zip") as zf:
        assert sorted(zf.namelist()) == ["FabStyle.exe", "recomp/3dsrecomp.exe"]


def test_package_macos_layout(tmp_path, monkeypatch):
    import plistlib

    pk = load_package()
    monkeypatch.setattr(pk.sys, "platform", "linux")  # no codesign on the made-up program
    build = make_tree(tmp_path / "build", {
        "FabStyle": b"\xcf\xfa\xed\xfe",
        "crates-notices.txt": b"zakuro 0.2.33 ZAKURO MIT",
    })
    tp = make_tree(tmp_path / "tp", {
        "moltenvk/MoltenVK/dynamic/dylib/macOS/libMoltenVK.dylib": b"\xcf\xfa\xed\xfe",
        "moltenvk/LICENSE": b"MOLTENVK APACHE",
        "cpython-macos/bin/python3.13": b"\xcf\xfa\xed\xfe",
        "cpython-macos/lib/python3.13/LICENSE.txt": b"PSF MAC",
        "cpython-macos/lib/python3.13/data.bin": b"b",
        "cpython-macos/lib/python3.13/site-packages/README.txt": b"r",
        "capstone-macos/capstone/__init__.py": b"",
        "capstone-macos/capstone-5.0.9.dist-info/LICENSE.TXT": b"BSD3",
        "mplus-rounded/MPLUSRounded1c-Medium.ttf": b"TTF",
        "mplus-rounded/OFL.txt": b"OFL TEXT",
        "3dsrecomp/bin/3dsrecomp": b"\xcf\xfa\xed\xfe",
        "3dsrecomp/LICENSE": b"RECOMP MIT",
        "llvm-mingw/LICENSE.TXT": b"LLVM",
    })
    tools = make_tree(tmp_path / "tools", {"fabstyle_tools/__init__.py": b""})
    arts = [{"name": n, "version": "1", "url": "https://example.invalid/x", "sha256": "0" * 64,
             "license": "MIT", "license_file": f, **({"platform": pl} if pl else {})}
            for n, f, pl in (("moltenvk", "LICENSE", "macos-arm64"),
                             ("cpython-macos", "lib/python3.13/LICENSE.txt", "macos-arm64"),
                             ("capstone-macos", "capstone-5.0.9.dist-info/LICENSE.TXT", "macos-arm64"),
                             ("mplus-rounded", "OFL.txt", "any"),
                             ("3dsrecomp", "LICENSE", "any"),
                             ("llvm-mingw", "LICENSE.TXT", None))]
    versions = tmp_path / "versions.json"
    versions.write_text(json.dumps({"artifacts": arts}), encoding="utf-8")
    (tmp_path / "LICENSE").write_text("FabStyle license\n", encoding="utf-8")
    (tmp_path / "README.txt").write_text("FabStyle\n", encoding="utf-8")
    tr = tmp_path / "tr" / "en"
    (tr / "msg").mkdir(parents=True)
    (tr / "persondata.json").write_text("{}", encoding="utf-8")

    pkg = pk.assemble_macos(build, tmp_path / "out", "0.4.0", pk.Sources(
        third_party=tp, tools=tools / "fabstyle_tools", versions=versions,
        license=tmp_path / "LICENSE", readme=tmp_path / "README.txt", translations=tr.parent,
        manifest=REPO / "recomplauncher.json"), icns=lambda png, out: out.write_bytes(b"icns"))

    assert pkg.name == "FabStyle-v0.4.0-macOS-arm64"
    plist = plistlib.loads((pkg / "FabStyle.app/Contents/Info.plist").read_bytes())
    assert (plist["CFBundleExecutable"], plist["CFBundleShortVersionString"]) == ("FabStyle", "0.4.0")
    # RecompLauncher reads the manifest beside the .app and runs the first non-Windows program.
    manifest = json.loads((pkg / "recomplauncher.json").read_text(encoding="utf-8"))
    for step in ("prepare", "start"):
        mac = [p for p in manifest[step]["program"] if not p.endswith((".exe", ".cmd", ".bat"))]
        assert mac and (pkg / mac[0]).exists(), (step, mac)
    res = "FabStyle.app/Contents/Resources/"
    for rel in ("FabStyle.app/Contents/MacOS/FabStyle", res + "icon.icns",
                res + "THIRD_PARTY_NOTICES.txt", "FabStyle.app/Contents/Frameworks/libMoltenVK.dylib",
                res + "python/bin/python3.13",
                res + "python/lib/python3.13/site-packages/fabstyle_tools/__init__.py",
                res + "python/lib/python3.13/site-packages/fabstyle_tools/translations/en/persondata.json",
                res + "python/lib/python3.13/site-packages/capstone/__init__.py",
                res + "recomp/3dsrecomp", res + "recomp/LICENSE-3dsrecomp.txt",
                res + "fonts/MPLUSRounded1c-Medium.ttf",
                "README.txt", "LICENSE.txt", "THIRD_PARTY_NOTICES.txt"):
        assert (pkg / rel).exists(), rel
    # A file at a bundle root breaks the signature; the marker never ships.
    assert sorted(p.name for p in (pkg / "FabStyle.app").iterdir()) == ["Contents"]
    assert not (pkg / res / "python/.sha256").exists()
    notices = (pkg / "THIRD_PARTY_NOTICES.txt").read_text(encoding="utf-8")
    assert "ZAKURO MIT" in notices and "MOLTENVK" in notices and "PSF MAC" in notices and "RECOMP MIT" in notices
    assert "LLVM" not in notices  # Windows-only artifact
    assert (tmp_path / "out" / "FabStyle-v0.4.0-macOS-arm64.zip").exists()
    # Bundled Python may hold .bin files; the exemption follows it into Contents/Resources.
    assert load_check().main([str(pkg), "--repo-root", str(tmp_path / "empty")]) == 0


def test_package_linux_layout(tmp_path):
    pk = load_package()
    build = make_tree(tmp_path / "build", {"FabStyle": b"\x7fELF", "crates-notices.txt": b"zakuro 0.2.33 ZAKURO MIT"})
    tp = make_tree(tmp_path / "tp", {
        "zig-linux/zig": b"\x7fELF",
        "zig-linux/LICENSE": b"ZIG MIT",
        "zig-linux/lib/libc/glibc/abilists": b"a",
        "zig-linux/lib/libc/mingw/x.c": b"c",
        "zig-linux/lib/libcxx/x.cpp": b"c",
        "cpython-linux/bin/python3.13": b"\x7fELF",
        "cpython-linux/lib/python3.13/LICENSE.txt": b"PSF LINUX",
        "cpython-linux/lib/python3.13/site-packages/README.txt": b"r",
        "cpython-linux/.sha256": b"x",
        "capstone-linux/capstone/__init__.py": b"",
        "mplus-rounded/MPLUSRounded1c-Medium.ttf": b"TTF",
        "mplus-rounded/OFL.txt": b"OFL TEXT",
        "3dsrecomp/bin/3dsrecomp": b"\x7fELF",
        "3dsrecomp/LICENSE": b"RECOMP MIT",
    })
    tools = make_tree(tmp_path / "tools", {"fabstyle_tools/__init__.py": b""})
    arts = [{"name": n, "version": "1", "url": "https://example.invalid/x", "sha256": "0" * 64,
             "license": "MIT", "license_file": f, "platform": "linux-x64"}
            for n, f in (("zig-linux", "LICENSE"), ("cpython-linux", "lib/python3.13/LICENSE.txt"))]
    versions = tmp_path / "versions.json"
    versions.write_text(json.dumps({"artifacts": arts}), encoding="utf-8")
    (tmp_path / "LICENSE").write_text("FabStyle license\n", encoding="utf-8")
    (tmp_path / "README.txt").write_text("FabStyle\n", encoding="utf-8")
    tr = make_tree(tmp_path / "tr", {"it/persondata.json": b"{}", "it/guide.md": b"g", "en/glossary.json": b"{}"})

    pkg = pk.assemble_linux(build, tmp_path / "out", "0.4.5", pk.Sources(
        third_party=tp, tools=tools / "fabstyle_tools", versions=versions,
        license=tmp_path / "LICENSE", readme=tmp_path / "README.txt", translations=tr,
        manifest=REPO / "recomplauncher.json"))

    assert pkg.name == "FabStyle-v0.4.5-Linux-x64"
    site = "python/lib/python3.13/site-packages/"
    for rel in ("FabStyle", "recomp/zig/zig", "recomp/zig/cc", "recomp/zig/LICENSE", "recomp/zig/lib/libc/glibc/abilists", "python/bin/python3.13", "recomp/3dsrecomp",
                site + "fabstyle_tools/translations/it/persondata.json", site + "capstone/__init__.py",
                "fonts/MPLUSRounded1c-Medium.ttf", "README.txt", "LICENSE.txt"):
        assert (pkg / rel).exists(), rel
    for rel in ("zakuro", "recomp/zig/lib/libc/mingw", "recomp/zig/lib/libcxx"):
        assert not (pkg / rel).exists(), rel
    assert b"\r" not in (pkg / "recomp/zig/cc").read_bytes()
    # a Steam Deck has no C headers: only with a named target does Zig use its own
    assert b" -target x86_64-linux-gnu." in (pkg / "recomp/zig/cc").read_bytes()
    assert not list(pkg.rglob("guide.md")) and not list(pkg.rglob("glossary.json"))
    assert not (pkg / "python/.sha256").exists()
    manifest = json.loads((pkg / "recomplauncher.json").read_text(encoding="utf-8"))
    for step in ("prepare", "start"):
        assert (pkg / manifest[step]["program"][-1]).exists(), step
    notices = (pkg / "THIRD_PARTY_NOTICES.txt").read_text(encoding="utf-8")
    assert "ZAKURO MIT" in notices and "ZIG MIT" in notices and "PSF LINUX" in notices
    assert (tmp_path / "out" / "FabStyle-v0.4.5-Linux-x64.zip").exists()
    assert load_check().main([str(pkg), "--repo-root", str(tmp_path / "empty")]) == 0


@pytest.mark.skipif(sys.platform == "win32", reason="unix modes and symlinks")
def test_zip_keeps_exec_bit_and_symlinks(tmp_path):
    import stat
    import zipfile

    pk = load_package()
    src = make_tree(tmp_path / "src", {"bin/python3.13": b"x", "lib/a.txt": b"a"})
    (src / "bin" / "python3.13").chmod(0o755)
    (src / "bin" / "python3").symlink_to("python3.13")
    pk.zip_tree(src, tmp_path / "t.zip")
    with zipfile.ZipFile(tmp_path / "t.zip") as zf:
        exe = zf.getinfo("bin/python3.13").external_attr >> 16
        link = zf.getinfo("bin/python3")
        assert exe & 0o111
        assert stat.S_ISLNK(link.external_attr >> 16)
        assert zf.read(link) == b"python3.13"


@pytest.mark.skipif(sys.platform == "win32", reason="symlinks")
def test_appdir_has_what_an_appimage_needs(tmp_path):
    pk = load_package()
    pkg = make_tree(tmp_path / "pkg", {"FabStyle": b"x", "recomplauncher.json": b"{}", "fonts/a.ttf": b"f"})
    app = pk.make_appdir(pkg, tmp_path / "FabStyle.AppDir")
    assert (app / "AppRun").resolve() == (app / "FabStyle").resolve()
    entry = (app / "fabstyle.desktop").read_text(encoding="utf-8")
    assert "Icon=fabstyle\n" in entry and (app / "fabstyle.png").exists() and (app / ".DirIcon").exists()
    assert (app / "fonts/a.ttf").exists() and (app / "recomplauncher.json").exists()  # RecompLauncher unpacks the AppImage


def test_versions_agree():
    """The program, the runtime and the READMEs of the packages."""
    version = load_package().project_version((REPO / "app" / "Cargo.toml").read_text(encoding="utf-8"))
    assert f"VERSION {version})" in (REPO / "CMakeLists.txt").read_text(encoding="utf-8")
    for name in ("README.txt", "README-Linux.txt", "README-macOS.txt"):
        first = (REPO / "packaging" / name).read_text(encoding="utf-8").splitlines()[0]
        assert first.endswith(f"v{version}"), name


def test_crate_notices(tmp_path):
    build_app = load_script("build_app")
    make_tree(tmp_path, {"n/Cargo.toml": b"", "a/LICENSE-MIT": b"SAME TEXT\n", "b/LICENSE": b"SAME TEXT\r\n", "w/LICENSE": b"W TEXT", "w/crates/z/src/l.rs": b""})

    def crate(name, folder, source="registry"):
        return {"id": name, "name": name, "version": "1.0", "license": "MIT", "repository": None, "source": source, "authors": [],
                "manifest_path": str(tmp_path / folder / "Cargo.toml")}

    def dep(name, kind=None):
        return {"pkg": name, "dep_kinds": [{"kind": kind}]}

    metadata = {"packages": [crate("app", "app"), crate("a", "a"), crate("b", "b"), crate("z", "w/crates/z", None), crate("t", "t"), crate("n", "n")],
                "resolve": {"root": "app", "nodes": [
                    {"id": "app", "deps": [dep("z"), dep("n"), dep("t", "dev")]}, {"id": "z", "deps": [dep("a"), dep("b"), dep("t", "build")]},
                    *({"id": n, "deps": []} for n in "abnt")]}}
    crates = build_app.crates_in(metadata)
    assert [c["name"] for c in crates] == ["a", "b", "n", "z"]
    text = build_app.crate_notices(crates)
    assert text.count("SAME TEXT") == 1 and "a 1.0, b 1.0" in text and "W TEXT" in text
    assert "n 1.0   by its contributors" in text
