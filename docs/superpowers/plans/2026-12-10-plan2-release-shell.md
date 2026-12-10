# Plan 2 — Release shell (R0–R2): toolchain, window/input/settings, launcher, Windows package

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** a Windows zip that turns the user's own decrypted FabStyle dump into the recompiled game on first run (bundled compiler), with keyboard/mouse/controller input, an in-game settings overlay, the English patch fetched from its author with consent, and a release pipeline ready for Linux/macOS.

**Architecture:** the release is built with llvm-mingw and ships an SDK (headers + static libs + `build.json`), the toolchain and an embeddable Python. A launcher (SDL3 + Dear ImGui) drives a Python build orchestrator that imports the dump, applies the patch, emits C and compiles/links `FabStyleGame.exe` in the user's data folder. The game exe runs the guest on its own thread while the main thread owns the window, input and the settings overlay.

**Decisions taken while planning (deviations from the addendum, recorded here):**
- Download and unzip of the patch happen in Python (stdlib `urllib`/`zipfile`, Task 7) instead of WinHTTP/libcurl + miniz: identical on every OS and no extra native dependency.
- The official patch zip is identified by its exact size plus the SHA-256 of `code.ips` after extraction, not by a SHA-256 of the whole zip: pinning that hash would mean downloading the 338 MB file during development, which needs the user's permission. Add the zip hash later if the user downloads it once.
- Numbering: this "Plan 2" is the release shell; the kernel/services work announced in the Plan 1 ledger becomes Plan 3 (and the later plans shift by one).

**Tech Stack:** C11 (generated), C++17 (runtime, game shell, launcher), Python 3 (stdlib + capstone), SDL3, Dear ImGui, llvm-mingw, CMake + Ninja, doctest, pytest, GitHub Actions.

**Spec:** `docs/superpowers/specs/2026-12-10-release-launcher-design.md` (addendum) and `docs/superpowers/specs/2026-12-10-fabstyle-pc-port-design.md` (main design).

## Global Constraints

- License MIT; dependencies only MIT/BSD/zlib/BSL/Apache-2.0(+LLVM exception)/PSF/ZPL/public domain; no GPL, no LGPL.
- No game data or patch data in the repository or the zip: no code.bin/NCCH/NCSD/CIA/romfs files, no generated C, no patch files. The package check (Task 9) enforces it.
- Every third-party artifact is pinned in `deps/versions.json` with URL, version, license, SHA-256; downloads verify the hash before use. Versions: latest stable at execution time.
- Generated code C11, runtime/shell/launcher C++17. Guest memory only through `MEM_*`.
- The tree builds with both presets: `win-clang` (dev, clang-cl) and `win-mingw` (release, llvm-mingw). ctest passes on both.
- Python tools use only the stdlib plus capstone; run as `python -I`.
- Accepted inputs: decrypted JP v1.0 dump only (`PRODUCT_CODE = "CTR-P-AFVJ"`, `CODE_SHA256 = "584ff53761d99437638c19dc3dcbff84a4832c0f4211b0e2befdfef5e4348375"`); English patch only `v0.9.5-beta` with `code.ips` SHA-256 `b5802567767d73b250b63d65c19298e05ca2622b160e818f33a6437652c728c1`.
- Patch source: `https://github.com/No-Check9467/FabStyle-English/releases/download/v0.9.5-beta/FabStyle-English-v0.9.5-beta-Emulator-Citra-Azahar-ManicEMU.zip` (337809216 bytes; inner layout `Citra/0004000000071D00/{romfs, exefs/code.ips}`). Credit: "English translation by No-Check9467 — https://github.com/No-Check9467/FabStyle-English".
- Network access only for that download and only after explicit consent in the UI.
- Data folder: `%APPDATA%\FabStyle\` (Linux `$XDG_DATA_HOME/fabstyle`, macOS `~/Library/Application Support/FabStyle`); portable mode when `portable.txt` sits next to the executable → `<exe dir>/data/`. Layout: `assets/`, `mods/0004000000071D00/`, `cache/<variant>/`, `config.ini`, `saves/`, `logs/`.
- Exit code contract of `FabStyleGame.exe`: 0 normal quit, 3 = "restart through launcher" (config changed something that needs rebuild/restart), other = error.
- Work style (user request): implementers draft code through the local LM Studio model one small function per request (≤ ~40 lines, `/no_think` recipe), review and test everything.

## Review Focus

1. An encrypted, non-Japanese or non-FabStyle dump is chosen → a clear message naming the reason; nothing is written to the data folder. (Task 6 `test_import_rejects_*`.)
2. The patch download fails mid-way, there is no internet, or the asset is gone/different size → a clear message, no partial files left in `mods/`, the "I already have the zip/folder" and "Japanese" choices still work. (Task 7 `test_download_*`.)
3. The install folder or data folder contains spaces or non-ASCII characters (e.g. `C:\Users\Niccolò\OneDrive\Desktop\FabStyle 0.1`) → import, build and launch still work. (Task 6 `test_build_paths_with_spaces_and_unicode`, Task 10 acceptance.)
4. A controller is unplugged/replugged or two controllers are connected while playing → no crash; input follows the device last used; settings show the right glyphs. (Task 4 `input_hotplug_*`.)
5. The compile step fails (antivirus lock, disk full, killed) → build reports the failing step and the log path; the cache is not marked valid and the next start rebuilds. (Task 6 `test_failed_build_leaves_cache_invalid`.)

---

### Task 1: llvm-mingw release preset and pinned dependencies

**Files:**
- Create: `deps/versions.json`, `scripts/fetch_deps.py`, `tests/tools/test_fetch_deps.py`
- Modify: `CMakePresets.json` (add `win-mingw`), `CMakeLists.txt`, `.gitignore` (`/third_party/`), `src/runtime/*` / `include/fabstyle/*` only where llvm-mingw needs it, `README.md` (dev section)

**Interfaces:**
- Produces: `third_party/<name>/` populated by `python -I scripts/fetch_deps.py [--only name,...]`; `deps/versions.json` entries `{name, version, url, sha256, license, license_file}` for `llvm-mingw` (ucrt, x86_64 host), `sdl3` (source), `imgui` (source, docking not needed), `cpython-embed` (amd64), `capstone` (win_amd64 wheel matching the embedded CPython); preset `win-mingw` using `third_party/llvm-mingw/bin/{clang,clang++}`.

- [ ] **Step 1: Write the failing tests** — `test_fetch_rejects_hash_mismatch` (serve a file from `http.server` on localhost with a wrong pinned hash → `FetchError`, target dir absent), `test_fetch_extracts_zip_atomically` (good hash → files present, no `.part` left), `test_versions_json_complete` (every entry has all six keys, sha256 is 64 hex, license is in the allowed list of Global Constraints).
- [ ] **Step 2: Run** `.venv/Scripts/python -I -m pytest tests/tools/test_fetch_deps.py -q` → FAIL (module missing).
- [ ] **Step 3: Implement `scripts/fetch_deps.py`** — `fetch(entry: dict, dest: Path) -> Path` (download to `.part`, verify SHA-256, extract zip/tar or keep wheel, rename into place), `main(argv)`. Fill `deps/versions.json` with real URLs and hashes measured now.
- [ ] **Step 4: Add preset `win-mingw`** (Ninja, `CMAKE_C_COMPILER`/`CMAKE_CXX_COMPILER` from `third_party/llvm-mingw/bin`, `RelWithDebInfo`, static libgcc/libstdc++ so the exe needs no DLLs) and make runtime, tests and `fabstyle_jp` build. Expected friction: `_ReadWriteBarrier`/asm barrier (already `__clang__` first), SEH `AddVectoredExceptionHandler` (available), `_mm_getcsr` (available), `__declspec` in armtest DLL. Keep `win-clang` working.
- [ ] **Step 5: Verify** `cmake --preset win-mingw && cmake --build --preset win-mingw && ctest --preset win-mingw` → all pass; `build/win-mingw/fabstyle_jp.exe --assets original_assets` prints `SVC 0x21 at 0x00104B30 r0=0FFFFFE8 r1=00000000 r2=00000000 r3=00000000`. Also `win-clang` still passes.
- [ ] **Step 6: Commit** `build: llvm-mingw release preset and pinned third-party fetch`.

### Task 2: Platform basics — data folder and config

**Files:**
- Create: `src/platform/paths.hpp/.cpp`, `src/platform/config.hpp/.cpp`, `tests/cpp/platform_test.cpp`
- Modify: `CMakeLists.txt` (static lib `fabstyle_platform`, add test file)

**Interfaces:**
- Produces: `fab::DataDirs fab::resolve_data_dirs(const std::filesystem::path& exe_dir)` → `{root, assets, mods, cache, logs, saves, config_file}` (portable rule from Global Constraints; creates missing dirs); `struct fab::Config` with sections `video{scale(1..8)=2, window_mode(windowed|borderless|fullscreen)=windowed, width=1200, height=720, vsync=true, layout(vertical|side|large_small|top_only)=vertical, filter(nearest|linear)=linear}`, `input{button_layout(positional|by_name)=positional, deadzone(0..0.9)=0.2, cursor_speed(0.1..5)=1.0, touch_button=right_stick_press}` plus binding tables (Task 4 fills them), `audio{master,music,voice,sfx (0..100)=80}`, `game{variant(en|jp)=en}`; `bool fab::load_config(path, Config&)` (missing file → defaults, unknown keys ignored, out-of-range values clamped), `bool fab::save_config(path, const Config&)` (atomic write).

- [ ] **Step 1: Write failing doctests** — `data_dirs_portable_when_marker_present`, `data_dirs_appdata_otherwise` (inject env), `data_dirs_handle_unicode_and_spaces`, `config_roundtrip_preserves_all_fields`, `config_clamps_out_of_range` (`scale=99` → 8), `config_missing_file_gives_defaults`, `config_save_is_atomic` (no partial file if the target is read-only).
- [ ] **Step 2: Run** ctest → FAIL (symbols missing).
- [ ] **Step 3: Implement** with `std::filesystem` (wide paths on Windows via `path`, never narrow `char*` for file names); INI format `[section]` / `key = value`, UTF-8.
- [ ] **Step 4: Run** ctest on both presets → PASS.
- [ ] **Step 5: Commit** `platform: data folder resolution and config.ini`.

### Task 3: Game shell — window, screens, guest thread

**Files:**
- Create: `src/game/main.cpp` (replaces `src/platform/main.cpp` as the game entry), `src/game/screens.hpp/.cpp`, `src/game/guest.hpp/.cpp`, `src/game/svc_trap.cpp` (replaces `src/platform/svc_trap.cpp`), `tests/cpp/game_shell_test.cpp`
- Modify: `CMakeLists.txt` (SDL3 + ImGui from `third_party/` as static libs `fab_sdl3`, `fab_imgui`; game exe target renamed `FabStyleGame_<variant>`; lib `fabstyle_game` with shell sources except `main.cpp`), `tests/tools/test_boot.py`

**Interfaces:**
- Consumes: Task 2 `resolve_data_dirs`, `Config`.
- Produces:
  - `fab::ScreenRects fab::layout_screens(Layout, int win_w, int win_h)` → integer rects for top (400×240 aspect) and bottom (320×240), centred, aspect preserved, no overlap; `top_only` returns an empty bottom rect.
  - `fab::GuestRunner` — `start(CPUContext&, GuestFunc entry)` runs the guest on a std::thread; `status()` returns `{running|halted|faulted, message}`. `svc_dispatch` (M1 trap) records `"SVC 0x%02X at 0x%08X …"` as the halt message and leaves the guest thread with `longjmp` to the runner's `setjmp` (generated code holds no C++ objects; document this).
  - `FabStyleGame_<v>.exe [--data <dir>] [--headless] [--trace-calls]`: `--headless` runs only the guest and prints the halt message to stdout then exits 0 (keeps `test_boot` meaningful); otherwise opens a window titled "FabStyle", draws the two screen areas (black) per `config.video.layout` and a status line, keeps running after the guest halts with `"Not playable yet: reached <halt message> (milestone M1)"`.
  - Exit code contract (Global Constraints).

- [ ] **Step 1: Write failing tests** — doctests `layout_vertical_fits_and_keeps_aspect` (1200×720 → both rects inside, aspect within 1 px), `layout_side_by_side`, `layout_top_only_hides_bottom`, `layout_tiny_window_never_negative`, `guest_runner_reports_halt_message` (fixture function that executes `svc 0x21` through the generated-code path from `tests/recomp_fixtures` or a hand-written GuestFunc calling `svc_dispatch` → status halted with the exact message, thread joined); pytest `test_boot_headless_prints_first_svc` (replaces the old boot test; skips without assets).
- [ ] **Step 2: Run** → FAIL.
- [ ] **Step 3: Implement** — SDL3 window + renderer, ImGui context (SDL3 renderer backend), frame loop at vsync, status text via ImGui; guest thread as above. Keep `fault.cpp` behaviour: a guest fault on the guest thread sets status `faulted` with the fault line instead of killing the window.
- [ ] **Step 4: Run** ctest (both presets) and `pytest tests/tools/test_boot.py -q` → PASS. Manually: launch windowed, see two screens and the M1 message; resize keeps aspect.
- [ ] **Step 5: Commit** `game: SDL3 window, screen layouts and guest thread`.

### Task 4: Input mapping (keyboard, mouse, gamepads)

**Files:**
- Create: `src/game/input.hpp/.cpp`, `tests/cpp/input_test.cpp`
- Modify: `src/platform/config.*` (bindings), `src/game/main.cpp` (feed SDL events)

**Interfaces:**
- Produces: `enum class fab::Btn { A, B, Select, Start, Right, Left, Up, Down, R, L, X, Y }` with `fab::hid_bit(Btn)` = bit index 0..11 in that order (3DS HID PAD layout); `struct fab::InputState { uint32_t buttons; int16_t circle_x, circle_y /* -156..156 */; bool touch; uint16_t touch_x, touch_y /* 0..319, 0..239 */; }`; `class fab::InputMapper` — `on_event(const SDL_Event&)`, `state() const`, `active_device()` (`keyboard|xbox|playstation|generic`), `set_bindings(...)`, `begin_capture(Btn)` for rebinding; default bindings: keyboard WASD = circle pad, arrows = D-pad, L/K/I/J = A/B/X/Y, Q/E = L/R, Enter/Backspace = Start/Select, left mouse on bottom-screen rect = touch; gamepad positional layout (east/south/north/west face buttons = A/B/X/Y), by-name layout (labelled A/B/X/Y), left stick + D-pad, shoulders = L/R, Start/Back = Start/Select, right stick moves a touch cursor at `cursor_speed`, `touch_button` taps, DualSense touchpad maps to the bottom screen; deadzone applied radially.

- [ ] **Step 1: Write failing doctests** (synthetic `SDL_Event`s, no hardware) — `keyboard_defaults_map_to_hid_bits`, `positional_vs_by_name_face_buttons`, `stick_deadzone_radial`, `mouse_touch_only_inside_bottom_rect` (uses `layout_screens`), `right_stick_cursor_moves_and_taps`, `dualsense_touchpad_maps_to_bottom_screen`, `input_hotplug_remove_readd_keeps_working`, `input_two_pads_last_used_wins`, `rebind_capture_replaces_binding_and_persists` (round-trip through `Config`).
- [ ] **Step 2: Run** → FAIL. **Step 3: Implement.** **Step 4: Run** both presets → PASS; manual check with one Xbox-style and one PlayStation controller if available (report which were tested).
- [ ] **Step 5: Commit** `game: keyboard, mouse and gamepad input mapping`.

### Task 5: Settings overlay (shared UI)

**Files:**
- Create: `src/ui/settings_ui.hpp/.cpp` (lib `fabstyle_ui`, used by game and launcher), `src/ui/glyphs.hpp/.cpp`, `tests/cpp/settings_ui_test.cpp`
- Modify: `src/game/main.cpp`, `CMakeLists.txt`

**Interfaces:**
- Consumes: `Config`, `InputMapper`, `layout_screens`.
- Produces: `struct fab::SettingsContext { Config* cfg; InputMapper* input; bool in_game; Capabilities caps; }` where `Capabilities{ bool rendering, audio; }` (both false today); `enum class fab::SettingsResult { None, Applied, RestartRequired, Closed }`; `fab::SettingsResult fab::draw_settings(SettingsContext&)` — tabs Video / Controls / Audio / Language / System / About; items whose capability is false are disabled with the tooltip "Available once rendering is implemented" / "…audio…"; Controls tab: live input test, per-device rebinding (uses `begin_capture`), layout, deadzone, cursor speed, reset; Language change sets `RestartRequired`; About shows project MIT notice, patch credit line (Global Constraints) and the third-party list from `THIRD_PARTY_NOTICES.txt` when present. Overlay open/close: Esc, F1, gamepad Guide/PS, Select+Start held 1 s; while open the guest is paused (`GuestRunner::pause/resume`) and game input is suppressed; ImGui gamepad navigation enabled.

- [ ] **Step 1: Write failing doctests** (ImGui headless: create context, fixed display size, no renderer, call `NewFrame`/`draw_settings`/`Render`) — `settings_draw_headless_no_asserts` (every tab), `language_change_requests_restart`, `disabled_items_when_capability_missing` (query via an exported list of disabled item ids), `video_changes_apply_to_config_and_save`, `overlay_toggle_combo_select_start_hold` (timed synthetic events), `overlay_pauses_guest`.
- [ ] **Step 2: Run** → FAIL. **Step 3: Implement.** **Step 4: Run** both presets → PASS; manual: open with Esc and with a controller, navigate with the pad, rebind a key, restart the game and see it persisted.
- [ ] **Step 5: Commit** `ui: in-game settings overlay shared with the launcher`.

### Task 6: Build orchestrator (`fabstyle_tools.build`)

**Files:**
- Create: `tools/fabstyle_tools/build.py`, `tools/fabstyle_tools/sdk.py`, `tests/tools/test_build.py`
- Modify: `tools/fabstyle_tools/extract.py` (expose a validation-only entry for the import step if missing), `CMakeLists.txt` (generate `sdk/build.json` at install time — consumed in Task 9)

**Interfaces:**
- Consumes: `extract.extract`, `variants.build_variant`, `recomp` package, `sdk/build.json` = `{cc, cxx_flags?, c_flags[], defines[], include_dirs[], libs[], link_flags[], runtime_version, toolchain_version}`.
- Produces: `python -I -m fabstyle_tools.build import --rom <file> --data <dir>` and `python -I -m fabstyle_tools.build game --variant {jp,en} --data <dir> --sdk <dir> --toolchain <dir> [--jobs N]`; stdout = one JSON object per line: `{"phase": "import|patch|variant|recomp|compile|link|done|error", "progress": 0..1, "message": str, "log": path?}`; exit 0 on success. Cache: `cache/<v>/manifest.json` with `cache_key = sha256(code_variant_sha + runtime_version + toolchain_version)` written **last** and only on success; a matching key skips work and reports `done` immediately. `game` output: `cache/<v>/FabStyleGame.exe`.

- [ ] **Step 1: Write failing tests** — `test_import_rejects_encrypted` / `test_import_rejects_wrong_product` / `test_import_rejects_not_a_rom` (synthetic NCSD/NCCH headers; data dir stays empty), `test_progress_lines_are_json`, `test_cache_key_changes_with_runtime_version`, `test_failed_build_leaves_cache_invalid` (fake toolchain script that fails at compile → exit ≠ 0, no manifest, error line names `compile` and the log), `test_build_paths_with_spaces_and_unicode` (fake toolchain records argv; every path argument survives), integration `test_game_build_jp_real` (skip without assets and without a toolchain: builds and runs `FabStyleGame.exe --headless` → the M1 line).
- [ ] **Step 2: Run** → FAIL. **Step 3: Implement** — parallel compile with `concurrent.futures.ThreadPoolExecutor` + `subprocess` (list argv, never `shell=True`), per-file logs appended to `logs/build.log`, cancellation via SIGINT/terminate leaves no manifest. **Step 4: Run** → PASS (integration with the dev toolchain and with `third_party/llvm-mingw`).
- [ ] **Step 5: Commit** `tools: build orchestrator for import, recompile and local link`.

### Task 7: English patch acquisition

**Files:**
- Create: `tools/fabstyle_tools/patch.py`, `tests/tools/test_patch.py`
- Modify: `tools/fabstyle_tools/build.py` (subcommand `patch`)

**Interfaces:**
- Produces: `python -I -m fabstyle_tools.build patch --data <dir> (--download | --from <zip-or-folder>)` with the same JSON progress lines (`phase: "patch"`, download progress in bytes). Download with `urllib.request` (HTTPS, system certificates), to `mods/.download.part`; accept only when size = 337809216; extract with `zipfile` only the `Citra/0004000000071D00/` subtree into `mods/.staging/`, reject entries with `..`/absolute paths, verify `exefs/code.ips` SHA-256, then rename to `mods/0004000000071D00/`. `--from` accepts the official zip, an extracted release folder, or a `0004000000071D00` folder; same verification. Any failure removes `.part`/`.staging` and leaves an existing valid install untouched.

- [ ] **Step 1: Write failing tests** (localhost `http.server` with a synthetic zip carrying the real layout and a fake `code.ips`; the expected hash is injected through a module constant override in the test) — `test_download_ok_installs_and_verifies`, `test_download_interrupted_cleans_up`, `test_download_wrong_size_rejected`, `test_download_unreachable_reports_error`, `test_from_zip_folder_and_titleid_folder`, `test_rejects_wrong_ips_hash`, `test_rejects_zip_slip`, `test_existing_install_kept_on_failure`.
- [ ] **Step 2: Run** → FAIL. **Step 3: Implement.** **Step 4: Run** → PASS.
- [ ] **Step 5: Commit** `tools: English patch download and verification`.

### Task 8: Launcher

**Files:**
- Create: `src/launcher/main.cpp`, `src/launcher/wizard.hpp/.cpp`, `src/launcher/process.hpp/.cpp`, `tests/cpp/launcher_test.cpp`
- Modify: `CMakeLists.txt` (target `FabStyle` = launcher; links `fabstyle_platform`, `fabstyle_ui`, SDL3, ImGui)

**Interfaces:**
- Consumes: Task 2 dirs/config, Task 5 `draw_settings` (`in_game = false`), Task 6/7 CLI and JSON lines, package layout of Task 9 (`python/`, `toolchain/`, `sdk/` next to the exe; overridable with `--python`, `--toolchain`, `--sdk` for dev runs).
- Produces: `class fab::ProcessRunner` (spawn with argv list, read stdout lines incrementally, wait, kill; wide-char command line on Windows); `class fab::Wizard` — pure state machine `NeedDump → ChoosePatch → Building → Ready → Running`, plus `Error{message, log}`; inputs are events (`DumpChosen(path)`, `PatchChoice{Download|From(path)|Japanese}`, `ProgressLine(json)`, `ProcessExited(code)`, `PlayPressed`, `GameExited(code)`), outputs are commands for the runner. Screens: dump picker (SDL3 `SDL_ShowOpenFileDialog`, filters `.3ds .cci .cia`), patch choice with the credit line and size, progress with phase/percent/log link, home (Play / Settings / About / Quit). `GameExited(3)` → rebuild if `config.game.variant` changed, then relaunch.

- [ ] **Step 1: Write failing doctests** — `wizard_first_run_full_path` (scripted events reach `Ready`), `wizard_skips_steps_when_assets_and_cache_valid`, `wizard_patch_download_failure_offers_other_choices`, `wizard_restart_code_triggers_rebuild_on_variant_change`, `process_runner_reads_lines_incrementally` (child = the test exe itself in a helper mode printing three lines), `process_runner_unicode_args`.
- [ ] **Step 2: Run** → FAIL. **Step 3: Implement.** **Step 4: Run** both presets → PASS; manual first-run walk-through in a temp data folder with the dev toolchain.
- [ ] **Step 5: Commit** `launcher: first-run wizard, build progress and game launch`.

### Task 9: Package assembly and data-leak guard

**Files:**
- Create: `scripts/package.py`, `scripts/check_package.py`, `packaging/README.txt` (user README, written in Task 10), `tests/tools/test_package.py`
- Modify: `CMakeLists.txt` (`install()` rules for launcher, SDK include/lib, `sdk/build.json`)

**Interfaces:**
- Produces: `python -I scripts/package.py --build build/win-mingw --out dist [--version X.Y.Z]` → `dist/FabStyle-<ver>-windows-x64/` with the layout of spec §4.1 and `dist/FabStyle-<ver>-windows-x64.zip`; toolchain pruned to what compiling and linking x86_64 C/C++ needs (other targets, docs, Python bindings removed); CPython embeddable with `fabstyle_tools` and capstone placed on its `._pth` path; `THIRD_PARTY_NOTICES.txt` generated from `deps/versions.json` + each `license_file`. `python -I scripts/check_package.py <dir-or-zip>` exits 1 listing offenders when it finds: extensions `.3ds .cci .cia .cxi .app .bin .ips .bcstm .moflex .g1t .g1m .g1a`, NCSD/NCCH magic at offset 0x100, a `romfs`/`exefs`/`0004000000071D00` path component, or any file > 1 MiB whose SHA-256 matches a hash list built from the local `original_assets/` and `mods/` when present.

- [ ] **Step 1: Write failing tests** — `test_check_flags_planted_rom_and_ips` (planted fake files and an NCCH magic), `test_check_passes_clean_tree`, `test_package_layout_and_notices` (fake build dir → expected tree, notices contain every dependency name and license), `test_python_embed_can_import_tools` (skip unless `third_party/cpython-embed` exists: run packaged python `-c "import fabstyle_tools.build, capstone"`).
- [ ] **Step 2: Run** → FAIL. **Step 3: Implement.** **Step 4: Run** → PASS; build a real package and record zip size and unpacked size.
- [ ] **Step 5: Commit** `packaging: windows zip assembly and data-leak guard`.

### Task 10: Release README, CI workflow, acceptance

**Files:**
- Create: `packaging/README.txt`, `.github/workflows/release.yml`, `scripts/acceptance.py`, `tests/tools/test_release_files.py`
- Modify: `CMakePresets.json` (placeholder presets `linux-x64`, `macos-arm64`, `macos-x64`, not built yet), `README.md` (link to releases, dev vs user instructions)

**Interfaces:**
- Produces: `packaging/README.txt` — English, with a short Italian section — covering requirements (own decrypted JP dump, Windows 10/11 x64, measured disk space from Task 9), first run step by step with expected times, data folder and portable mode, default controls table (keyboard and controller), how to open settings, troubleshooting (encrypted dump, antivirus blocking the compiler, disk space, where logs are), credits (patch by No-Check9467 with link, not included in the package and downloaded from the author's release; project MIT; third parties in THIRD_PARTY_NOTICES), legal note (no game data included, FabStyle © its owners, not affiliated), "technical preview: not playable yet". `release.yml`: on tag `v*`, windows job: checkout, `fetch_deps.py`, configure/build/test `win-mingw` (tests that need the game skip), `package.py`, `check_package.py`, upload zip to a **pre-release** with notes from README credits; `linux`/`macos` jobs present with `if: false` and a comment on what they need. `scripts/acceptance.py --zip <zip> --rom <file>`: unzip into a temp dir whose path has spaces and non-ASCII, run the packaged python build (`import`, `patch --from mods`, `game --variant en`) with `PATH` reduced to the Windows system dirs, then `FabStyleGame.exe --headless` → M1 line.

- [ ] **Step 1: Write failing tests** — `test_readme_has_credits_and_requirements` (contains the credit line, the patch URL, "decrypted", "not included"), `test_workflow_yaml_valid` (parse with a minimal YAML subset loader or `json`-compatible check; windows job active, linux/macos `if: false`), `test_acceptance_script_dry_run` (`--dry-run` prints the planned steps).
- [ ] **Step 2: Run** → FAIL. **Step 3: Implement.** **Step 4: Run** → PASS; run `scripts/acceptance.py` locally on the real zip and the real dump; record the output.
- [ ] **Step 5: Commit** `release: README, CI workflow and acceptance script`.
- [ ] **Step 6 (controller, needs the user's go-ahead):** push tag `v0.1.0-preview` so the workflow publishes the pre-release; the repository is private until the user makes it public.
