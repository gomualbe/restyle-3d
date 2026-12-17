# restyle-3d

[![Support on Ko-fi](https://img.shields.io/badge/Ko--fi-support%20the%20project-FF5E5B?logo=ko-fi&logoColor=white)](https://ko-fi.com/gomualbe)

Port of the Nintendo 3DS game FabStyle (CTR-P-AFVJ) to Windows and macOS (Apple Silicon): a launcher that runs the game with
the Zakuro emulator today, and a static-recompilation runtime in development. MIT licensed. No game data or generated code is committed.

See `AGENT.md` for contributor rules.

## Releases

Releases are published on GitHub: https://github.com/gomualbe/restyle-3d/releases

**v0.3.0** is the first playable release: it runs FabStyle with the bundled
[Zakuro](https://github.com/fearkov/zakuro) emulator (v0.2.33, MIT), with a launcher that checks
your dump and installs the English patch. Our own static-recompilation runtime is still in
development and will replace Zakuro later. Windows x64 zip, about 31 MB (106 MB from v0.3.2, which adds the movie build tools). The earlier
v0.1.0-preview was a technical preview that was never published. The package also ships
`recomplauncher.json`, so it can be installed from [RecompLauncher](https://recomplauncher.com).

**v0.3.1** is the first stable release: same game setup as v0.3.0 (no new setup needed), plus
instructions for smooth cutscene movies (recompile the game once in Zakuro, see Players step 4).

**v0.3.2** makes movies smooth by itself: after setup the launcher builds the game's code once
(about four minutes) with the bundled 3dsrecomp and C compiler, no Zakuro steps needed.

**v0.3.3** adds macOS on Apple Silicon (macOS 12 or later): `FabStyle-v<version>-macOS-arm64.zip`,
about 43 MB, with the same launcher, Zakuro, the English patch option and smooth movies (built with
Apple's compiler tools; the launcher offers to install them if they are missing).

**v0.4.0** brings our own English translation, included in the package: no download and no
third-party patch. At setup it is written from your dump: all dialogue and menu text, character
names and titles, with a sharper font. Text drawn as pictures (Skip/OK/Yes/No buttons, the title
menu, some tabs) and cutscene subtitles are still Japanese-only and come in later releases.

- Releases: https://github.com/gomualbe/restyle-3d/releases
- Players: see the Players section below. Developers: see the Developers section below.

## Players

1. **Download and unzip.** Get `FabStyle-v<version>-Windows-x64.zip` from the
   [Releases page](https://github.com/gomualbe/restyle-3d/releases) and extract it anywhere (about
   390 MB unpacked); spaces and non-ASCII characters in the path are fine. Or install FabStyle from
   RecompLauncher.
2. **Start `FabStyle.exe`** and follow the three steps: choose your own decrypted Japanese dump of
   CTR-P-AFVJ (`.3ds` or `.cci`; encrypted dumps are rejected), pick English (our
   translation, included) or Japanese, then press Play.
3. **Controls and troubleshooting.** See `README.txt` inside the zip.
4. **Smooth movies.** After setup FabStyle builds the game's code once with the bundled
   [3dsrecomp](https://github.com/fearkov/3dsrecomp) (MIT) and a trimmed llvm-mingw C compiler,
   both in the `recomp` folder. It takes about four minutes and makes cutscene movies about ten
   times faster. You can skip it; the game still runs, and FabStyle asks again on the next start.

### macOS (Apple Silicon)

1. Download `FabStyle-v<version>-macOS-arm64.zip` from the Releases page and unzip it.
2. FabStyle is not notarized, so macOS blocks it the first time. In Terminal run
   `xattr -dr com.apple.quarantine ` followed by the path to `FabStyle.app` (drag the app into the
   window), or use **Open Anyway** in System Settings > Privacy & Security after a blocked attempt.
3. Open `FabStyle.app` and follow the same steps as on Windows. The smooth-movies build takes about
   a minute and needs Apple's Command Line Tools; FabStyle offers to install them, or you can skip.
4. Data, saves and logs are in `~/Library/Application Support/FabStyle/`. See `README.txt` in the
   zip for controls and troubleshooting.

## Support

If you enjoy the project, you can support it on Ko-fi: https://ko-fi.com/gomualbe

Thank you to our [supporters](SUPPORTERS.md)!

## Developers

### What you provide

- A **decrypted** Japanese dump of CTR-P-AFVJ as `.3ds`/`.cci`, or a decrypted `.cia`.
  Encrypted NCCH images are rejected.

### Extract

    .venv\Scripts\python -I -m fabstyle_tools.extract "<dump.3ds>" original_assets

### Build (Windows)

Requires Visual Studio 2022 (clang-cl), CMake >= 3.25 and Ninja on PATH.

    scripts\build.cmd
    ctest --preset win-clang

`build\win-clang\FabStyleGame_jp.exe` is built when `original_assets` is extracted.
`FabStyleGame_en.exe` runs the same code; its English text comes from the files `prepare --english`
writes under `mods\0004000000071D00\`.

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
    .venv\Scripts\python -I scripts\check_package.py dist\FabStyle-v0.4.0-Windows-x64.zip
    .venv\Scripts\python -I scripts\acceptance.py --zip dist\FabStyle-v0.4.0-Windows-x64.zip --rom "<dump.3ds>"

`acceptance.py` unpacks the zip into a temporary folder (with spaces and non-ASCII characters),
runs the manifest's prepare command for Japanese and English with the packaged Python and a reduced
PATH, then runs Zakuro headless and checks that the game draws.
The CMake placeholder presets `linux-x64` and `macos-x64` are hidden and not yet supported.

### Build and package (macOS, Apple Silicon)

Requires Xcode Command Line Tools, CMake >= 3.25, Ninja, Python 3.10+ and Rust (cargo, for 3dsrecomp).
The `macos-arm64` preset builds the launcher only (`FAB_LAUNCHER_ONLY`).

    python3 scripts/fetch_deps.py --platform macos-arm64
    cmake --preset macos-arm64 && cmake --build --preset macos-arm64
    ./build/macos-arm64/launcher_tests
    python3 -I scripts/package.py --platform macos-arm64 --build build/macos-arm64 --out dist

### Run

    build\win-clang\FabStyleGame_jp.exe --assets original_assets

Milestone M1 loads the code, runs it up to the first SVC, prints
`SVC 0x21 at 0x00104B30 ...` and exits 0.

### Python tools

    py -3.10 -m venv .venv
    .venv\Scripts\python -m pip install -e .[dev]
    .venv\Scripts\python -I -m pytest -q
