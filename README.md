# restyle-3d

Static-recompilation port of the Nintendo 3DS game FabStyle (CTR-P-AFVJ) to Windows (SDL2 + OpenGL).
MIT licensed. No game data, patch content or generated code is committed.

See `docs/superpowers/specs/` for the design and `AGENT.md` for contributor rules.

## What you provide

- A **decrypted** Japanese dump of CTR-P-AFVJ as `.3ds`/`.cci`, or a decrypted `.cia`.
  Encrypted NCCH images are rejected.
- The English patch (FabStyle-English v0.9.5-beta), obtained separately. Copy its contents to
  `mods/0004000000071D00/romfs/` and `mods/0004000000071D00/exefs/code.ips`.

## Extract

    .venv\Scripts\python -I -m fabstyle_tools.extract "<dump.3ds>" original_assets

## Build (Windows)

Requires Visual Studio 2022 (clang-cl), CMake >= 3.25 and Ninja on PATH.

    scripts\build.cmd
    ctest --preset win-clang

`build\win-clang\FabStyleGame_jp.exe` is built when `original_assets` is extracted.
`FabStyleGame_en.exe` is built only when `mods\0004000000071D00\exefs\code.ips` is present.

## Release build (llvm-mingw, `win-mingw` preset)

No Visual Studio needed. Fetch the pinned toolchain and libraries first (into the git-ignored
`third_party\`, SHA-256 verified against `deps\versions.json`):

    .venv\Scripts\python -I scripts\fetch_deps.py [--only llvm-mingw,sdl3,...]

Then:

    cmake --preset win-mingw
    cmake --build --preset win-mingw
    ctest --preset win-mingw

The executables link statically (libgcc, libstdc++, winpthread), so they need no extra DLLs.
`build\win-mingw\FabStyleGame_jp.exe --assets original_assets` prints the same M1 line.

The list of generated `funcs_NNN.c` chunks is read at configure time. After a recompiler change
that adds or removes a chunk, run `scripts\build.cmd` a second time.

## Run

    build\win-clang\FabStyleGame_jp.exe --assets original_assets

Milestone M1 loads the code, runs it up to the first SVC, prints
`SVC 0x21 at 0x00104B30 ...` and exits 0.

## Python tools

    py -3.10 -m venv .venv
    .venv\Scripts\python -m pip install -e .[dev]
    .venv\Scripts\python -I -m pytest -q
