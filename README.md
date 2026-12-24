# FabStyle in your language, on your PC and Mac

[![Support on Ko-fi](https://img.shields.io/badge/Ko--fi-support%20the%20project-FF5E5B?logo=ko-fi&logoColor=white)](https://ko-fi.com/gomualbe)
[![Latest release](https://img.shields.io/github/v/release/gomualbe/restyle-3d?include_prereleases&label=download)](https://github.com/gomualbe/restyle-3d/releases)

**restyle-3d** lets you play **FabStyle** (Nintendo 3DS, Japan only) on Windows, macOS
and Linux, in English, German, Spanish, French, Italian or Portuguese. Bring your own copy of the game, open the launcher, pick a language, and play.

> **Like the project?** It is free and made in my spare time. A coffee on
> [Ko-fi](https://ko-fi.com/gomualbe) keeps it going. Thank you to our [supporters](SUPPORTERS.md)!

## What you get

- **The whole game in six languages** (English, Deutsch, Español, Français, Italiano, Português do Brasil): dialogue, menus, names, the glossary, buttons and labels, month names.
- **Subtitles** in the same language on movies and voiced scenes.
- **One-click setup**: the launcher checks your copy and writes the translation. Nothing else to download.
- **Smooth movies**: the game's code is built once for your computer (a few minutes, optional).
- **Windows x64**, **macOS on Apple Silicon** (macOS 12 or later) and **Linux x64**.
- The original Japanese is in the same list.

You need your own **decrypted** dump of the Japanese cartridge (CTR-P-AFVJ, `.3ds` or `.cci`). No game
data is included.

## Players

### Windows

1. Download `FabStyle-v<version>-Windows-x64.zip` from the
   [Releases page](https://github.com/gomualbe/restyle-3d/releases) and unzip it anywhere.
2. Open `FabStyle.exe`.
3. Choose your dump, pick a language from the list, confirm, and press **Play**.

That's it. Controls and troubleshooting are in `README.txt` inside the zip.

### macOS (Apple Silicon)

1. Download `FabStyle-v<version>-macOS-arm64.zip` from the
   [Releases page](https://github.com/gomualbe/restyle-3d/releases) and unzip it.
2. FabStyle is not notarized, so macOS blocks it the first time. In Terminal run
   `xattr -dr com.apple.quarantine ` followed by the path to `FabStyle.app` (drag the app into the
   window), or use **Open Anyway** in System Settings > Privacy & Security.
3. Open `FabStyle.app` and follow the same steps as on Windows.

Data, saves and logs are in `~/Library/Application Support/FabStyle/`.

### Linux (x64)

1. Download `FabStyle-v<version>-Linux-x64.zip` from the
   [Releases page](https://github.com/gomualbe/restyle-3d/releases) and unzip it (`unzip` keeps the
   programs executable).
2. Run `./FabStyle` in the unzipped folder and follow the same steps as on Windows.

It needs glibc 2.35 or later (Ubuntu 22.04, Debian 12, Fedora 36 or newer), the ALSA library and, for
smooth movies, `gcc` or `clang`. Data, saves and logs are in `~/.local/share/fabstyle/`. The Linux
version is new: please report problems.

### RecompLauncher

FabStyle can also be installed from [RecompLauncher](https://recomplauncher.com): the zip ships
`recomplauncher.json`. Tick one language during setup.

### Smooth movies

After setup FabStyle offers to build the game's code once with the bundled
[3dsrecomp](https://github.com/fearkov/3dsrecomp) (MIT): about four minutes on Windows (with a trimmed
llvm-mingw C compiler) or one on a Mac (with Apple's Command Line Tools, which it offers to install).
On Linux it uses your system's compiler.
Movies then play about ten times faster. You can skip it; the game still runs.

## Releases

| Version | What's new |
|---------|------------|
| **v0.4.5** | German, Spanish, French and Brazilian Portuguese. |
| v0.4.1 | Italian, a language list in the launcher, a first Linux version, glossary entries under the right letter, about a hundred English corrections. |
| v0.4.0 | Our own English translation, included (no download, no third-party patch), English subtitles, month names, English sound menu. |
| v0.3.3 | macOS on Apple Silicon. |
| v0.3.2 | Smooth movies built automatically after setup. |
| v0.3.1 | First stable release. |
| v0.3.0 | First playable release, with the [Zakuro](https://github.com/fearkov/zakuro) emulator (v0.2.33, MIT). |

All downloads: https://github.com/gomualbe/restyle-3d/releases

## Credits

- **[Zakuro](https://github.com/fearkov/zakuro)** by fearkov (MIT) runs the game. We ship v0.2.33 with a
  small patch of ours that draws the subtitles (`packaging/zakuro/`).
- **[3dsrecomp](https://github.com/fearkov/3dsrecomp)** by fearkov (MIT) builds the smooth-movie code.
- **The English text** was translated with Claude and fixed by hand. The subtitles were transcribed from
  the game's audio with whisper.cpp and translated the same way.
- **The Italian text** was machine-translated with a local Qwen model, then corrected with Claude and by
  hand. It has not been read in full by a person: if you find a mistake, please open an issue.
- **The German, Spanish, French and Portuguese texts** were translated from our English with Claude and, in part, a local Qwen model corrected with Claude, by meaning
  and within the space on the screen. They have not been read in full by a person either: corrections are welcome.
- **Thanks to No-Check9467**, whose [English patch](https://github.com/No-Check9467/FabStyle-English)
  served as a checklist of what needed translating. None of its text or pictures is used.
- FabStyle is (c) 2011 KOEI TECMO GAMES. This project is not affiliated with them or with Nintendo.

Our own static-recompilation runtime, which will replace the emulator one day, is in development.
restyle-3d is MIT licensed; no game data or generated code is committed.

## Developers

See `AGENT.md` for contributor rules.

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
    .venv\Scripts\python -I scripts\build_zakuro.py

`build_zakuro.py` builds Zakuro v0.2.33 with our patches in `packaging/zakuro/` (subtitles) into
`third_party\zakuro\`; it needs Rust (rustup, `stable-x86_64-pc-windows-gnu`).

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
    .venv\Scripts\python -I scripts\check_package.py dist\FabStyle-v0.4.5-Windows-x64.zip
    .venv\Scripts\python -I scripts\acceptance.py --zip dist\FabStyle-v0.4.5-Windows-x64.zip --rom "<dump.3ds>"

`acceptance.py` unpacks the zip into a temporary folder (with spaces and non-ASCII characters),
runs the manifest's prepare command for Japanese and English with the packaged Python and a reduced
PATH, then runs Zakuro headless and checks that the game draws.
The CMake placeholder preset `macos-x64` is hidden and not yet supported.

### Build and package (macOS, Apple Silicon)

Requires Xcode Command Line Tools, CMake >= 3.25, Ninja, Python 3.10+ and Rust (cargo, for 3dsrecomp).
The `macos-arm64` preset builds the launcher only (`FAB_LAUNCHER_ONLY`).

    python3 scripts/fetch_deps.py --platform macos-arm64
    python3 scripts/build_zakuro.py --platform macos-arm64
    cmake --preset macos-arm64 && cmake --build --preset macos-arm64
    ./build/macos-arm64/launcher_tests
    python3 -I scripts/package.py --platform macos-arm64 --build build/macos-arm64 --out dist --version 0.4.5

### Build and package (Linux x64)

Requires gcc or clang, CMake >= 3.25, Ninja, Python 3.10+, Rust and the development packages listed in
`.github/workflows/release.yml`. The `linux-x64` preset builds the launcher only.

    python3 scripts/fetch_deps.py --platform linux-x64
    python3 scripts/build_zakuro.py --platform linux-x64
    cmake --preset linux-x64 && cmake --build --preset linux-x64
    ./build/linux-x64/launcher_tests
    python3 -I scripts/package.py --platform linux-x64 --build build/linux-x64 --out dist

### Run

    build\win-clang\FabStyleGame_jp.exe --assets original_assets

Milestone M1 loads the code, runs it up to the first SVC, prints
`SVC 0x21 at 0x00104B30 ...` and exits 0.

### Python tools

    py -3.10 -m venv .venv
    .venv\Scripts\python -m pip install -e .[dev]
    .venv\Scripts\python -I -m pytest -q
