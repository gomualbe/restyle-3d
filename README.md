# restyle-3d

Static-recompilation port of the Nintendo 3DS game FabStyle (CTR-P-AFVJ) to Windows (SDL2 + OpenGL).
MIT licensed. No game data, patch content or generated code is committed.

See `docs/superpowers/specs/` for the design and `AGENT.md` for contributor rules.

## Releases

Releases are published on GitHub: https://github.com/gomualbe/restyle-3d/releases

**v0.1.0-preview** is the first preview release. It is not published yet: once the maintainer
tags it, it appears on the Releases page as a pre-release *technical preview* (Windows x64 zip,
about 104 MB). It boots to the first system call and then stops with "Not playable yet".
The zip contains no game data. You need your own decrypted Japanese dump of `CTR-P-AFVJ`.

- Releases: https://github.com/gomualbe/restyle-3d/releases
- Players: see the Players section below. Developers: see the Developers section below.

## Players

1. **Download and unzip.** Get `FabStyle-<version>-windows-x64.zip` from the
   [Releases page](https://github.com/gomualbe/restyle-3d/releases) and extract it to a folder of
   your choice (about 392 MB unpacked, plus the data folder; see `packaging/README.txt` for sizes).
   Spaces and non-ASCII characters in the path are fine.

2. **Run the first-run wizard.** Start `FabStyle.exe` and follow it:
   - Point it at your own decrypted Japanese dump of CTR-P-AFVJ (`.3ds`, `.cci` or `.cia`).
     Encrypted dumps are rejected.
   - Optionally apply the English patch (v0.9.5-beta, 338 MB), which is **not** included in the
     download.
   - The wizard then builds the game for you.

3. **Controls and troubleshooting.** See `packaging/README.txt` inside the zip.

Technical preview: the game stops with "Not playable yet".

## Developers

### What you provide

- A **decrypted** Japanese dump of CTR-P-AFVJ as `.3ds`/`.cci`, or a decrypted `.cia`.
  Encrypted NCCH images are rejected.
- The English patch (FabStyle-English v0.9.5-beta), obtained separately. Copy its contents to
  `mods\0004000000071D00\romfs\` and `mods\0004000000071D00\exefs\code.ips`.

### Extract

    .venv\Scripts\python -I -m fabstyle_tools.extract "<dump.3ds>" original_assets

### Build (Windows)

Requires Visual Studio 2022 (clang-cl), CMake >= 3.25 and Ninja on PATH.

    scripts\build.cmd
    ctest --preset win-clang

`build\win-clang\FabStyleGame_jp.exe` is built when `original_assets` is extracted.
`FabStyleGame_en.exe` is built only when `mods\0004000000071D00\exefs\code.ips` is present.

### Release build (llvm-mingw, `win-mingw` preset)

No Visual Studio needed. Fetch the pinned toolchain and libraries first (into the git-ignored
`third_party\`, SHA-256 verified against `deps\versions.json`):

    .venv\Scripts\python -I scripts\fetch_deps.py [--only llvm-mingw,sdl3,...]

Then:

    cmake --preset win-mingw
    cmake --build --preset win-mingw
    ctest --preset win-mingw

The executables link statically (libc++, libunwind, compiler-rt), so they need no extra DLLs.
`build\win-mingw\FabStyleGame_jp.exe --assets original_assets` prints the same M1 line.

The list of generated `funcs_NNN.c` chunks is read at configure time. After a recompiler change
that adds or removes a chunk, run `scripts\build.cmd` a second time.

### Package and acceptance

    .venv\Scripts\python -I scripts\package.py --build build\win-mingw --out dist
    .venv\Scripts\python -I scripts\check_package.py dist\FabStyle-0.1.0-preview-windows-x64.zip
    .venv\Scripts\python -I scripts\acceptance.py --zip dist\FabStyle-0.1.0-preview-windows-x64.zip --rom "<dump.3ds>"

`acceptance.py` unpacks the zip into a temporary folder (with spaces and non-ASCII characters),
runs the packaged Python and toolchain with a reduced PATH, and checks the M1 line.
The CMake placeholder presets `linux-x64`, `macos-arm64` and `macos-x64` are hidden and not yet
supported.

### Run

    build\win-clang\FabStyleGame_jp.exe --assets original_assets

Milestone M1 loads the code, runs it up to the first SVC, prints
`SVC 0x21 at 0x00104B30 ...` and exits 0.

### Python tools

    py -3.10 -m venv .venv
    .venv\Scripts\python -m pip install -e .[dev]
    .venv\Scripts\python -I -m pytest -q
