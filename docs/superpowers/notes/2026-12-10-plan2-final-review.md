# Final whole-branch review — Plan 2 (release shell)

Range: 08f34ef..e4ebefd (branch plan2-release-shell, 20 commits). Reviewer: opus, read-only.
Inputs: spec (release-launcher-design), plan (Global Constraints + Review Focus), ledger progress.md,
and the source at head. I reviewed it in passes by contract (build.py/patch.py/sdk.py, launcher
wizard/commands/process/main, game main/window/guest, paths/config/utf8path, CMake SDK tree,
package/check_package/acceptance, release workflow, packaging README). I did not re-run any suites.

## Strengths

- The JSON-lines contract is solid. `emit`/`emit_error` always write ASCII JSON
  (`ensure_ascii=True`, build.py:136,145). The launcher parser decodes `\uXXXX` and surrogate pairs
  back to UTF-8 (wizard.cpp:77-94), so non-ASCII log paths survive a cp1252 pipe from end to end.
- `failed_phase` (R6b) is emitted for every error path, including unexpected exceptions
  (build.py:427-439). No traceback can reach the launcher as the only output.
- Cache invalidation on failure is correct. build.py unlinks `manifest.json` before any work
  (build.py:278) and writes it last (build.py:308). The launcher keys "cache valid" on the manifest,
  so Review Focus 5 holds.
- Cancel is well designed (R8c). Closing stdin triggers the watcher thread in Python. A Job
  Object with KILL_ON_JOB_CLOSE kills the tree (process.cpp:85-92), the job is terminated after the
  grace period (process.cpp:127), and `os._exit` avoids the daemon-reader shutdown crash.
- The SDK contract is clean. `build.json` lists only relative include/lib entries and fixed flags
  (`-static -mwindows`), with no machine paths baked in. `runtime_version` hashes the SDK libs
  (sdk.py:215-226), so the cache key in build.py tracks runtime changes.
- Every Windows boundary is wide/UTF-8: `CreateProcessW` with correct MSVCRT quoting
  (process.cpp:23-39), SDL_main UTF-8 argv, `u8path` everywhere argv or dialogs meet
  `std::filesystem`, and the wide `GetEnvironmentVariableW` for APPDATA.
- Package hygiene: check_package uses magic, path-component and hash checks plus an extension
  check outside toolchain/ and python/. `package.py` runs it on both the folder and the zip.
  THIRD_PARTY_NOTICES includes the mingw-w64 CRT and winpthreads texts. The only network call is
  `patch.download_zip`, and only `--download` reaches it.
- Zip handling is hardened: drive-relative parts, backslashes and `..` are rejected, the target is
  re-checked with `resolve().relative_to` (patch.py:28-68), and `.old-` recovery and staging are
  cleaned on every run.

## Issues

### Critical

None.

### Important

**I1. On start the launcher trusts any existing manifest and never checks the cache key. After an
update it launches a stale game exe.**
- File: src/launcher/wizard.cpp:176-180 (`cache_valid` only tests that `manifest.json` exists) and
  wizard.cpp:204-211 (goes straight to Ready/Launch).
- What's wrong: spec §76 makes the cache key SHA(code) + runtime/SDK version + toolchain version,
  and only build.py computes it (build.py:262-276). The data folder persists across releases
  (%APPDATA%\FabStyle). A user who unpacks 0.1.1 (new `sdk/lib`, new runtime) therefore gets Ready
  and runs the 0.1.0 `FabStyleGame.exe` until something else invalidates the cache. Plan 3 ships
  runtime changes, so this hits the first update.
- Fix: verify the cache once per launcher session. In `advance()`, when `cache_valid()` is true but
  the cache has not been verified yet this session, issue `CommandKind::Build` anyway. build.py
  answers `"up to date"` within seconds on a key match (IPS apply and a hash only). Set a
  `verified_` flag on a Build exit of 0. Add a wizard doctest
  (`wizard_verifies_cache_once_per_session`).

**I2. Cancelling the patch download leaves up to 338 MB in `mods/` (Review Focus 2).**
- File: tools/fabstyle_tools/build.py:373-378 (`_on_stdin_eof` calls `os._exit(130)` directly) and
  patch.py:179-202 (cleanup lives in a `finally` that `os._exit` skips).
- What's wrong: Cancel closes stdin, the watcher calls `os._exit`, and `mods/.download.part` plus
  `mods/.staging/` stay on disk. Only the next `patch` run cleans them. If the user then picks
  "Play in Japanese", they stay forever. Review Focus 2 says "no partial files left in mods/". The
  same applies when a Quit kills the job (unavoidable there, but the next launcher start should
  clean up).
- Fix: in `_on_stdin_eof`, before `os._exit`, call a small `patch.cleanup_partial(data / "mods")`
  that unlinks `.download.part` and rmtrees `.staging`. Store `data` in a module global set by
  `_dispatch`. Also call `patch.recover_old_install` and the same cleanup from `run_game` and from
  `import`, or from the launcher's `Wizard::start`, so a hard-killed run is cleaned on the next
  start. Add a test that drives `main([... "--cancel-on-stdin-eof"])` with a stalled local HTTP
  server and closes stdin.

**I3. The game Error screen points at `logs/game.log`, which nothing writes. Game output is
discarded.**
- File: src/launcher/wizard.cpp:327-328 (`fail_to_error(..., dirs_.logs / "game.log")`);
  src/launcher/main.cpp:133-137 (game stdout/stderr lines go through `parse_progress_line` and are
  dropped); src/game/main.cpp:79-130 (all diagnostics go to stderr of a GUI-subsystem exe).
- What's wrong: when the game exits with code 1 (missing exheader, unreadable code.bin,
  `load_code` failure) or 127, the user sees "game exited with code 1" and a log path that does not
  exist. Spec §116 asks for a log to attach to bug reports.
- Fix: in `pump_process`, when `app.proc_is_game`, append each line to `dirs.logs/game.log`.
  Truncate the file at Launch in `start_command` and write it as UTF-8 through `std::ofstream` on
  the `fs::path`. This is about 10 lines and needs no game-side change.

**I4. `ctx.config_file.string()` can throw or garble on non-ASCII data folders (deferred "FIX IN
FINAL WAVE", T9).**
- File: src/ui/settings_ui.cpp:344.
- What's wrong: `path::string()` converts to the ANSI code page. A profile name outside that page
  (Cyrillic, CJK, or `ò` on a non-1252 system) throws `system_error` inside the ImGui frame, which
  terminates the launcher or the game when the System tab opens. This tab is shared by both
  executables.
- Fix: `fab::path_to_utf8(ctx.config_file).c_str()`. Grep confirms it is the last narrow
  conversion of a path in src/.

**I5. The shipped toolchain contains LGPL-2.1 headers, against Global Constraint 1. This needs
explicit user sign-off before release (ruling R9b).**
- File: scripts/package.py:88 (copies `toolchain/include` wholesale); plan Global Constraints
  line 20 ("no GPL, no LGPL").
- What's wrong: R9b accepted shipping llvm-mingw's Wine-derived LGPL-2.1 headers and said "tell
  the user". Nothing in the ledger records that the user was told or agreed. This is a deviation
  from a stated constraint, not a code bug.
- Fix: ask the user explicitly before merge or tag. If they accept, record the decision in the
  spec/plan and mention it in THIRD_PARTY_NOTICES' preface. If they decline, the alternative is a
  different sysroot (a large change, Plan 3).

**I6. The spec's pre-release acceptance has not been met. The launcher binary was never run from
the package.**
- File: spec §130 ("primo avvio completo (import, patch, compilazione, avvio) su una macchina
  senza strumenti di sviluppo, overlay e input funzionanti, uscita pulita"); scripts/acceptance.py
  drives python.exe and the game directly and never runs `FabStyle.exe`.
- What's wrong: these paths are untested in the real package: SDL file and folder dialogs with
  non-ASCII paths, Cancel, Play → exit 0/3/other, the minimise/restore cycle, overlay open/close,
  controller hotplug, and the real 338 MB download.
- Fix: this is a release gate, not a merge gate. Before pushing the `v0.1.0-preview` tag, do a
  manual run of the packaged `FabStyle.exe` from a non-ASCII folder:
  - import;
  - Download, then Cancel, then check that mods/ is clean (verifies I2);
  - local zip;
  - build, then Play;
  - in the overlay, change Language so the game exits 3, then check that the launcher rebuilds
    and relaunches;
  - close the game (exit 0 → Ready).

  Also do one real download if the user consents. Record the results in the ledger.

### Minor — triage of the ledger's deferred items and new findings

**Fix now (cheap, user-visible, or a release gate):**

- **M1 (T6 deferred). A cache hit does not require `cache/<v>/code.bin`.**
  - File: tools/fabstyle_tools/build.py:270-274.
  - What's wrong: if code.bin is missing, the `en` exe falls back (paths.cpp:95-103) to
    `assets/exefs/code.bin`, which is the Japanese code, and nothing says so.
  - Fix: add `and code_path.exists()` to the cache-hit condition. This becomes more important
    with I1's per-session verification.
- **M2. Consent wording.**
  - File: src/launcher/main.cpp:239-242; packaging/README.txt step 3 says "the wizard asks your
    consent first"; spec §74 says "chiede consenso".
  - What's wrong: the size and source text are drawn *below* the button, and there is no confirm
    step.
  - Fix: move the credit, link and size above the button, and either add an
    `SDL_ShowMessageBox` Yes/No ("Download 338 MB from github.com?") or reword the README to
    "clicking Download starts the 338 MB download from the author's GitHub release".
- **M3. packaging/README.txt step 5 says "The game starts".**
  - What's wrong: after the build the wizard goes to Ready, and the user presses Play
    (wizard.cpp:288).
  - Fix: reword the README to "press Play".
- **M4 (T10 deferred). CI runs only `test_release_files.py`; spec §105 requires every test that
  does not need the game. The CI pipeline itself has never run.**
  - Fix: run `pytest tests/tools`, with tests that need `original_assets/` or `mods/` skipping
    when those are absent (check that they skip cleanly). Before tagging, trigger one
    `workflow_dispatch` run to prove that ninja exists on the runner and that ctest passes
    headless (T10 deferred: "CI headless ctest unverified", "ninja from runner image").
- **M5. The progress screen title reads "Building game" during dump import and before the first
  patch line.**
  - File: src/launcher/main.cpp:267.
  - Fix: pick the title from the wizard's active command (Import / Patch / Build), not from
    `p.phase`.

**Can wait (Plan 3+ or Linux/macOS ports):**

- **T1:** untested zip-slip/rerun/--only paths in fetch_deps; refetch rename window; redundant
  --target; unicorn faulthandler noise. These are developer tooling only.
- **T2:**
  - No test that saves over an existing config, and no C++ unicode config test.
  - APPDATA > MAX_PATH silently falls back to `<exe>/data` (paths.cpp:40).
  - `create_directories` errors are ignored.
  - Wide-string test paths and the atomic test are Windows-only. Fix these when the Linux
    preset lands.
- **T3:**
  - Unguarded `<windows.h>` in fault.cpp/memory.cpp needs per-platform sources (Linux/macOS port).
  - SDL_GetBasePath trailing separator.
  - Pause test timing.
  - Shutdown hangs if the guest never halts (guest.cpp:14-17 joins). Harmless at M1, where the
    guest halts at the first SVC; it must be fixed in Plan 3 once the guest runs freely.
  - Windowed screens not checked visually (I6 covers it).
- **T4:** capture compares key names case-sensitively; `touch_button` never sets a 3DS button;
  no hardware check (I6 covers it).
- **T5:** sliders save on every drag frame (an atomic rename at about 60/s; consider
  save-on-release in Plan 3); duplicated tab names; raw hex live test; pad labels ignore
  ButtonLayout; Width/Height steppers removed.
- **T6:** `_CANCEL` stays set (the process exits anyway); paths.cpp reopens the namespace; the dev
  `en` target may prefer a stray code.bin (dev only); win-clang SDK guard; .gitattributes. Import
  extracts to `%TEMP%` (build.py:39), so the system drive needs about 1 GB free even in portable
  mode. Document this in the README's disk-space section, or extract to `data/.import-tmp` in
  Plan 3.
- **T7:** junctions pass `is_symlink` (the embedded CPython is 3.13, so use `is_junction()` when
  convenient; the folder is the user's own); root folder not checked; `recover_old_install`
  raises a bare OSError (caught by build.py:437 and reported as a JSON error, so it is
  acceptable); NUL in names.
- **T8:** POSIX ProcessRunner stub (Linux/macOS port); the E2E test does not pass
  `--cancel-on-stdin-eof`. Manual flows are covered by I6.
- **T9:** notices preface wording (fold in I5's note); generator not closed in check_package;
  `u8path` deprecated in C++20 (the project is C++17); SDL install into the prefix root; CRLF in
  the CMakeLists block.
- **T10:** README.md:53 lists VS/clang-cl without saying it is the *dev* preset (clarify when
  convenient); actions pinned by tag, not SHA (do this before the first public tag if you want
  supply-chain hardening, since the job has `contents: write`); a manual-run version becomes the
  branch name.

**New, can wait:**

- **Quitting the launcher while the game runs kills the game.**
  - File: src/launcher/main.cpp:436-438 with process.cpp:85-89 (KILL_ON_JOB_CLOSE also applies to
    Launch).
  - What's wrong: the launcher sits minimized during play. Closing it from the taskbar, or a
    launcher crash, ends the game with no save. It is harmless at M1 (no saves).
  - Fix (Plan 3): do not use a kill-on-close job for `CommandKind::Launch`, or ask for
    confirmation on Quit while Running.
- **The System tab lacks "open data folder", "open log" and "Recompile" (spec §76 and §95).**
  - Fix: add them in Plan 3. Recompile = delete `cache/<v>/manifest.json`, then `start()`.
- **A double-clicked `cache/<v>/FabStyleGame.exe` in portable mode resolves the data folder
  relative to `cache/<v>/` and so uses %APPDATA%.**
  - File: src/game/main.cpp:124-125.
  - Fix: document that the game is started through the launcher only, or have build.py drop a
    `data_root.txt` next to the exe.
- **The release publishes no SHA-256 checksum file next to the zip** (.github/workflows/release.yml:74).

## Declined to judge

- R9b (LGPL toolchain headers): this is a licensing policy decision for the user, not a code
  defect. Raised as I5 for sign-off only.
- The en romfs overlay is not used by the game: explicitly Plan 3 (R6c, spec §132).
- The audio and rendering capabilities are disabled: this is the planned preview state.
- Patch download in Python instead of WinHTTP/libcurl + miniz: a plan deviation recorded and
  justified in the plan header.
- The official zip is identified by size + `code.ips` hash instead of a zip SHA-256: a recorded
  plan decision (the zip has not been downloaded during development).
- Performance of 64 KiB-granularity progress lines (about 5k JSON lines per download): a
  negligible cost, so not judged.
- Whether Ninja is preinstalled on `windows-latest`: I could not check this read-only. It is
  folded into M4's dispatch run.

## Recommendations

- Make I1 and I2 one small "launcher session hygiene" change: verify the cache and clean
  stale `mods/` staging on every launcher start.
- Extend scripts/acceptance.py with a `--launcher-smoke` mode that starts `FabStyle.exe --data
  <tmp>` and checks that it reaches Ready (the cache exists). It is cheap and catches packaged
  SDL/static-link regressions that the current script cannot see.

## Assessment

**Ready to merge: With fixes.**

**Reasoning:** the contracts between launcher, build.py, patch.py, the SDK and the game hold, and
the non-ASCII path story is correct end to end. The remaining problems are small and local:
stale-cache launch after an update (I1), the leftover partial download on cancel (I2), the missing
game log (I3), the settings `.string()` crash (I4) and M1–M5. I5 (LGPL sign-off) and I6 (manual
launcher acceptance) gate the release tag, not the merge.
