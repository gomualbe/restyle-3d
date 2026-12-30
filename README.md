# FabStyle in your language, on your PC, Mac and Steam Deck

**English** · [Deutsch](README.de.md) · [Español](README.es.md) · [Français](README.fr.md) · [Italiano](README.it.md) · [Português](README.pt.md)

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
- **One window**: menu, settings, controls, saved states and the game itself, in your language. Keyboard, mouse, touch and controllers.
- **Smooth movies**: the game's code is built once for your computer (a few minutes, optional).
- **Windows x64**, **macOS on Apple Silicon** (macOS 12 or later), **Linux x64** and **Steam Deck** (AppImage).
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

### Linux (x64) and Steam Deck

1. Download `FabStyle-v<version>-Linux-x64.AppImage` from the
   [Releases page](https://github.com/gomualbe/restyle-3d/releases) and make it executable
   (Properties, or `chmod +x`).
2. Open it and follow the same steps as on Windows.

On a **Steam Deck** do this in desktop mode, setup included, then add the AppImage to Steam as a
non-Steam game: from then on it starts in gaming mode too.

It needs glibc 2.35 or later (SteamOS 3, Ubuntu 22.04, Debian 12, Fedora 36 or newer) and the ALSA
library. The same files are also in a zip. Data, saves and logs are in `~/.local/share/fabstyle/`. The
Linux version is new: please report problems.

### RecompLauncher

FabStyle can also be installed from [RecompLauncher](https://recomplauncher.com): every package ships
`recomplauncher.json`. Tick one language during setup, and leave **Smooth movies** on to build their code then.
Play opens the game directly; its settings are on the game's page.

### Smooth movies

After setup FabStyle offers to build the game's code once with the bundled
[3dsrecomp](https://github.com/fearkov/3dsrecomp) (MIT): about four minutes on Windows (with a trimmed
llvm-mingw C compiler) or one on a Mac (with Apple's Command Line Tools, which it offers to install).
On Linux the compiler ([Zig](https://ziglang.org)) is included.
Movies then play about ten times faster. You can skip it; the game still runs.

## Releases

| Version | What's new |
|---------|------------|
| **v0.5.2** | The launcher has a way to support the project: a Ko-fi card with a QR code. READMEs in six languages. |
| v0.5.1 | RecompLauncher: Play opens the game directly, settings and smooth movies are in the launcher, and the AppImage works with it. |
| v0.5.0 | Menu and game in one window, controls page, saved states, everything in your language; AppImage for Linux and Steam Deck. |
| v0.4.5 | German, Spanish, French and Brazilian Portuguese. |
| v0.4.1 | Italian, a language list in the launcher, a first Linux version, glossary entries under the right letter, about a hundred English corrections. |
| v0.4.0 | Our own English translation, included (no download, no third-party patch), English subtitles, month names, English sound menu. |
| v0.3.3 | macOS on Apple Silicon. |
| v0.3.2 | Smooth movies built automatically after setup. |
| v0.3.1 | First stable release. |
| v0.3.0 | First playable release, with the [Zakuro](https://github.com/fearkov/zakuro) emulator (v0.2.33, MIT). |

All downloads: https://github.com/gomualbe/restyle-3d/releases

## Credits

- **[Zakuro](https://github.com/fearkov/zakuro)** by fearkov (MIT) runs the game. v0.2.33 is inside
  our program, with small patches of ours for the subtitles and the menus (`packaging/zakuro/`).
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

This is our own runtime, still in development. Requires Visual Studio 2022 (clang-cl), CMake >= 3.25 and Ninja on PATH.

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

### The FabStyle program

`app/` is the program players open: our menus in Rust with Zakuro v0.2.33 inside. The same commands work
on Windows, macOS (Xcode Command Line Tools) and Linux (gcc, `libasound2-dev`, `libudev-dev`, `pkg-config`);
they need Python 3.10+, git and Rust (rustup; on Windows `stable-x86_64-pc-windows-gnu` needs no Visual Studio).

    python scripts/fetch_deps.py --platform windows|macos-arm64|linux-x64
    python scripts/build_app.py
    python scripts/build_app.py --no-checkout --test

`build_app.py` puts Zakuro's pinned source with the patches in `packaging/zakuro/` into `build/zakuro-src`
and builds into `build/app/release`.

### Package and acceptance

    python -I scripts/package.py --platform windows|macos-arm64|linux-x64
    python -I scripts/check_package.py dist/FabStyle-v0.5.2-Windows-x64.zip
    python -I scripts/acceptance.py --zip dist/FabStyle-v0.5.2-Windows-x64.zip --rom "<dump.3ds>"

Each package is made on its own system; Linux also gets an AppImage. `acceptance.py` (Windows) unpacks the
zip into a temporary folder (with spaces and non-ASCII characters), runs the setup tool for
Japanese and English with the packaged Python and a reduced PATH, then runs the game in `FabStyle.exe`
with no window and checks that it draws.

### Run

    build\win-clang\FabStyleGame_jp.exe --assets original_assets

Milestone M1 loads the code, runs it up to the first SVC, prints
`SVC 0x21 at 0x00104B30 ...` and exits 0.

### Python tools

    py -3.10 -m venv .venv
    .venv\Scripts\python -m pip install -e .[dev]
    .venv\Scripts\python -I -m pytest -q
