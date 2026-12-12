# FabStyle v0.3.0 Zakuro Release Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A playable portable Windows zip (FabStyle launcher + Zakuro) with RecompLauncher support and a restyled launcher.

**Architecture:** A new `prepare` CLI in `fabstyle_tools.build` checks the dump and installs/removes the English patch in a Zakuro data folder; both RecompLauncher (via `recomplauncher.json`) and `FabStyle.exe` run it, then start `zakuro/zakuro.exe <rom> --data <data>`. Packaging drops toolchain/sdk and adds Zakuro, the manifest and a font.

**Tech Stack:** Python 3.13 (stdlib), C++20 + SDL3 + Dear ImGui, pytest, CTest.

**Spec:** `docs/superpowers/specs/2026-12-12-zakuro-release-design.md`

## Global Constraints

- Version string: `0.3.0`; zip name `FabStyle-v0.3.0-Windows-x64.zip`; done marker `{data}/prepared-0.3.0`.
- Title id `0004000000071D00`; product code `CTR-P-AFVJ`; dump extensions `.3ds`, `.cci` only (Zakuro does not read `.cia`).
- Zakuro: v0.2.33, `https://github.com/fearkov/zakuro/releases/download/v0.2.33/zakuro-windows-x86_64.zip`, MIT, SHA-256 pinned in `deps/versions.json` (computed once from the downloaded file).
- Font: M PLUS Rounded 1c Medium, SIL OFL 1.1, from the google/fonts repo, SHA-256 pinned.
- No game data, no patch content, no generated C in the repo or the zip. MIT, no GPL code.
- qwen (local) writes code and tests; hand fixes minimal and disclosed; Opus reviews the branch.

## Review Focus

- Player unticks English after an English prepare: `prepare` without `--english` must remove `{data}/mods/0004000000071D00` (game back to Japanese). Test in Task 1.
- Encrypted, wrong-region or `.cia` dump: last stdout line `wrong-input game <reason>`, exit code 2, nothing written. Test in Task 1.
- ROM path with spaces and non-ASCII characters through launcher -> prepare -> Zakuro argv. Test in Task 3 (argv) and acceptance (Task 5).
- Prepare cancelled during the 338 MB download: no `prepared-0.3.0`, no half-installed mods (existing `run_patch` staging). Test in Task 1.
- Dump moved or deleted after prepare: standalone launcher returns to the dump screen instead of starting Zakuro on a missing file. Test in Task 3.

---

### Task 1: `prepare` command

**Files:**
- Modify: `tools/fabstyle_tools/extract.py` (add `check_dump`), `tools/fabstyle_tools/build.py` (subcommand)
- Test: `tests/tools/test_prepare.py`

**Interfaces:**
- Produces: `extract.check_dump(rom: Path) -> None` raising `ValueError` with a reason (wrong extension, product code, encrypted, code.bin hash) — reads only headers and ExeFS.
- Produces: `build.PREPARED = "prepared-0.3.0"`; `build.run_prepare(rom: Path, data: Path, english: bool, patch_from: Path | None) -> int`.
- Produces CLI: `python -I -m fabstyle_tools.build prepare --rom R --data D [--english | --patch-from Z] [--cancel-on-stdin-eof]`. JSON progress lines as other commands (phases `check`, `patch`, `done`). Bad dump: prints `wrong-input game <reason>` as the last line, exit 2. Other failure: existing error line, exit 1.
- Behaviour: delete `D/PREPARED` first; check dump; English -> `patch.run_patch(D, download=True)` or `src=Z`; Japanese -> remove `D/mods/0004000000071D00`; write `D/PREPARED` containing `en` or `jp`.

- [ ] Step 1: tests (monkeypatch `extract.check_dump`/`patch.run_patch` where the real ROM is not needed):
  `test_prepare_japanese_writes_marker_and_removes_mods`, `test_prepare_english_calls_run_patch_download`, `test_prepare_patch_from_passes_source`, `test_prepare_bad_dump_wrong_input` (stdout last line starts `wrong-input game `, rc 2, no marker), `test_prepare_failed_patch_leaves_no_marker`, `test_check_dump_rejects_cia_extension`, `test_check_dump_real_rom` (skip when `FabStyle (Japan).3ds` is absent).
- [ ] Step 2: run, expect FAIL. Step 3: implement. Step 4: `.venv\Scripts\python -I -m pytest -q tests/tools/test_prepare.py` PASS. Step 5: commit.

### Task 2: Zakuro dependency, manifest and package

**Files:**
- Modify: `deps/versions.json` (zakuro, mplus-rounded font entries), `scripts/fetch_deps.py` (non-zip font file if needed), `scripts/package.py`, `scripts/check_package.py`, `CMakeLists.txt` (`VERSION 0.3.0`)
- Create: `packaging/recomplauncher.json`
- Test: `tests/tools/test_package.py` (extend), `tests/tools/test_manifest.py`

**Interfaces:**
- Package top level: `FabStyle.exe`, `zakuro/zakuro.exe`, `zakuro/LICENSE`, `fonts/MPLUSRounded1c-Medium.ttf`, `fonts/OFL.txt`, `python/`, `recomplauncher.json`, `README.txt`, `LICENSE.txt`, `THIRD_PARTY_NOTICES.txt`. No `toolchain/`, no `sdk/`. Zip `FabStyle-v0.3.0-Windows-x64.zip`.
- Manifest (exact): `$schema` `https://recomplauncher.com/schema/recomplauncher.json`, `format` 1, `name` `FabStyle`, `repo` `gomualbe/restyle-3d`; input `game` (label naming the decrypted Japanese CTR-P-AFVJ dump, formats file `3ds`,`cci`); `prepare` program `["python/python.exe"]`, args `["-I","-m","fabstyle_tools.build","prepare","--rom","{input:game}","--data","{data}"]`, label `Checking your copy and setting up the game`, done `["{data}/prepared-0.3.0"]`, option `english` (label `English translation (FabStyle-English v0.9.5-beta, 338 MB download)`, args `["--english"]`, license name `FabStyle-English`, url `https://github.com/No-Check9467/FabStyle-English`); start program `["zakuro/zakuro.exe"]`, args `["{input:game}","--data","{data}"]`; `saves` `["{data}/user/savedata"]`; `exit_codes` `{"0":"ok"}`.

- [ ] Step 1: tests: `test_manifest_shape` (load the JSON, assert the exact values above), `test_assemble_layout` (assemble from fake sources: Zakuro and fonts present, no toolchain/sdk), `test_notices_include_zakuro_and_font`.
- [ ] Step 2-4: fail, implement, pass (`pytest -q tests/tools/test_package.py tests/tools/test_manifest.py`). Step 5: commit.

### Task 3: Launcher flow on Zakuro

**Files:**
- Modify: `src/platform/config.hpp/.cpp` (`GameConfig::rom` string, key `[game] rom`), `src/launcher/wizard.hpp/.cpp`, `src/launcher/commands.cpp`, `src/launcher/main.cpp`
- Test: `tests/cpp/launcher_test.cpp`

**Interfaces:**
- `CommandKind { None, Prepare, Launch }`; `Command{kind, path (rom), variant ("en"/"jp"), from (patch zip/folder, optional)}`.
- States: `NeedDump -> ChooseLanguage -> Preparing -> Ready`, `Running`, `Error`. `start()`: rom missing on disk or no `<data>/prepared-0.3.0` -> NeedDump (rom known but marker missing -> ChooseLanguage). Dump chosen -> stored in config -> ChooseLanguage. Choice -> Prepare. Prepare exit 0 -> Ready; exit 2 -> NeedDump with the `wrong-input` reason; other -> Error.
- argv: Prepare `{python,-I,-m,fabstyle_tools.build,prepare,--rom,<rom>,--data,<data>,[--english | --patch-from <z>],--cancel-on-stdin-eof}`; Launch `{<install>/zakuro/zakuro.exe, <rom>, --data, <data>}` plus `--fullscreen` when window mode is not Windowed and `--scale <n>` from `video.scale`.
- Remove Import/Build/PatchDownload/PatchFrom kinds from the launcher (the python commands stay).

- [ ] Step 1: tests in `launcher_test.cpp`: `wizard_fresh_needs_dump`, `wizard_dump_then_language_then_prepare_en`, `wizard_prepare_wrong_input_returns_to_dump`, `wizard_missing_rom_after_prepare_needs_dump`, `argv_prepare_and_launch` (a rom path with a space and `é`).
- [ ] Step 2-4: fail, implement, build `cmake --build --preset <existing preset> --target launcher_test FabStyle` and run `ctest -R launcher` PASS. Step 5: commit.

### Task 4: Launcher restyle

**Files:**
- Create: `src/launcher/theme.hpp/.cpp`
- Modify: `src/launcher/main.cpp`, `CMakeLists.txt`

**Interfaces:**
- `void apply_theme(ImGuiStyle& s)`; `bool load_fonts(ImGuiIO& io, const std::filesystem::path& font_dir)` (falls back to the default font, returns false, when the file is missing); `void draw_steps(int current)` (1 Dump, 2 Language, 3 Play).
- Palette (dark base): background `#1E1424`, card `#2B1D33`, accent plum `#B04A8C`, accent hover `#C95FA3`, pink text accent `#F2A7CF`, text `#F4EEF6`, dim text `#A898B0`. Rounding: window 12, frame 10, grab 10. Base font 18 px, title 30 px. Centered card 560 px wide; progress bar 28 px high with `xx.x MB of yy.y MB (zz%)`.

- [ ] Step 1: build `FabStyle`, take screenshots of each screen (dev run with `--data` on a temp dir). Step 2: commit.

### Task 5: Docs, package build and acceptance

**Files:**
- Modify: `README.md`, `packaging/README.txt`, `scripts/acceptance.py`

- [ ] Step 1: README/packaging README for v0.3.0 (Zakuro runtime, RecompLauncher, English option, credits Zakuro and the translators; our runtime in development).
- [ ] Step 2: `python scripts/fetch_deps.py`, configure/build Release, `python scripts/package.py`, `python scripts/check_package.py <zip>` clean.
- [ ] Step 3: acceptance from the unpacked zip: prepare jp, prepare en with `--patch-from` the local patch, Zakuro `--headless 5500 --mute` reaches more than 20000 draws for en; then the full pytest suite and ctest.
- [ ] Step 4: commit; Opus whole-branch review; fixes; ask the user before tag/release.
