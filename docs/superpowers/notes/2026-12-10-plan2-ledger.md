# SDD ledger — plan: docs/superpowers/plans/2026-12-10-plan2-release-shell.md
Spec: docs/superpowers/specs/2026-12-10-release-launcher-design.md (+ main design). Branch plan2-release-shell from main 08f34ef.
Ruling: implementers haiku + local LLM micro-requests; reviewers opus (user preference) — cost: more fix rounds on hard tasks.
Ruling: downloads of pinned third-party build deps (llvm-mingw, SDL3, ImGui, CPython embed, capstone) are covered by the user's standing "install/update everything needed" permission; the 338 MB patch zip is NOT downloaded during development (tests use synthetic zips).

## Preflight
| Tasks | Shared file/interface | Finding | Ruling |
|---|---|---|---|
| T1→T3 | third_party/sdl3, imgui fetched by T1, built by T3 CMake | consistent | — |
| T2→T4 | Config binding tables (T2 struct, T4 fills) | T2 must include an empty-but-serialisable bindings section | P1 |
| T3→T5 | GuestRunner pause/resume used by T5, not in T3 Interfaces | gap | P2 |
| T3→T6/T9 | game shell lib + SDL/ImGui must be linkable from sdk/lib for the locally linked FabStyleGame.exe | T3 must build shell as static lib separate from main.cpp (stated) | — |
| T5→T9 | About tab reads THIRD_PARTY_NOTICES.txt (optional when absent) | consistent | — |
| T6→T9 | sdk/build.json: T6 produces at CMake level, T9 installs | T6 integration test needs an sdk dir in dev | P3 |
| T6/T7→T8 | build.py subcommands import/patch/game + JSON lines | consistent | — |
| T9 | check_package extension list includes .bin/.app | could false-flag toolchain/python files | P4 |
| T1 | own text | tests + preset + fetch consistent | — |
| T2 | own text | consistent | — |
| T3 | own text | replaces src/platform/main.cpp & svc_trap.cpp; old targets fabstyle_<v> renamed FabStyleGame_<v>; test_boot replaced | — |
| T4 | own text | consistent | — |
| T5 | own text | headless ImGui test needs font atlas build without renderer — fine | — |
| T6 | own text | consistent | — |
| T7 | own text | consistent | — |
| T8 | own text | consistent | — |
| T9 | own text | consistent apart from P4 | — |
| T10 | own text | YAML test must be stdlib-only | — |
Ruling P1: T2's Config has `input.keyboard` / `input.gamepad` binding maps (Btn/axis name → key/button name strings) with empty defaults; T4 supplies defaults and validation — cost: none.
Ruling P2: T3 adds `GuestRunner::pause()/resume()/paused()`; cooperative — the guest checks the flag at svc_dispatch and dispatch_indirect/dispatch_jump entry (only safe points). With M1 the guest halts at the first SVC anyway; documented — cost: pause latency until next safe point in later plans.
Ruling P3: CMake writes a dev SDK tree at `<build>/sdk/` (include/, lib/, build.json) as a post-build step for every preset; T6 tests use it; T9 installs the same tree — cost: none.
Ruling P4: check_package applies extension checks everywhere except under `toolchain/` and `python/`; magic-byte, path-component and hash checks apply to every file — cost: a renamed ROM under toolchain/ would pass the extension check but still hit the magic/hash checks.
Task 1: dispatched implementer (haiku), base 08f34ef
Task 1: implementer DONE commit 1200859 (concerns: unicorn faulthandler noise pre-existing?, CPython 3.13.17, imgui tag archive)
Task 1: review clean (spec ok, quality approved). Minors deferred: README:115 says libgcc/libstdc++ (llvm-mingw uses libc++/libunwind/compiler-rt) -> fix in T10 README pass; mingw-w64 CRT + winpthreads licenses -> T9 THIRD_PARTY_NOTICES; untested zip-slip/rerun/--only paths; refetch rename window; redundant --target; unicorn faulthandler noise (check vs 08f34ef later).
Task 1: complete (commits 08f34ef..1200859, review clean)
Task 2: dispatched implementer (haiku), base 1200859
Task 2: implementer DONE_WITH_CONCERNS 6c346a7 (red step not run; width/height clamp 1..16384 = acceptable builder call; read-only rename test Windows-specific; T3 must link fabstyle_platform)
Task 2: review clean, 8 minors deferred (no save-over-existing test; no unicode config test in C++ (reviewer verified manually); APPDATA>MAX_PATH silent fallback; create_directories errors ignored; wide-string test paths non-portable -> fix when Linux preset lands; atomic test case2 Windows-only).
Ruling: mods/0004000000071D00/ and cache/<variant>/ are created by their writers (T7 patch.py, T6 build.py) — they own those paths — cost if wrong: one mkdir in a later fix.
Task 2: complete (commits 1200859..6c346a7, review clean)
Ruling R3a: guest-fault exit code 3 (fault.cpp ExitProcess(3)) collides with the exit-code contract (3 = restart via launcher) -> change to 5; windowed mode reports faults as runner status `faulted` instead of exiting — cost: anyone relying on code 3 for faults (only Plan 1 docs) must update.
Task 3: dispatched implementer (haiku), base 6c346a7
Task 3: implementer DONE_WITH_CONCERNS b2c9ca6 (VEH longjmps directly instead of RIP-redirect trampoline; large_small=side; pause no ack, dtor may hang if guest never reaches safe point; pytest 59)
Task 3: review -> 3 Important (headless exit 5 not 4 for unimplemented/thumb; --data only partly applied; unguarded windows.h/GetModuleFileNameW + Win32 GetCurrentThreadId in runtime). Minors (deferred): see task-3-review.md. Fix round 1 -> resume implementer.
Task 3: fix round 1/5 (3 addressed, 0 open; commits b2c9ca6..c547f63)
Task 3: minor (deferred): fault.cpp/memory.cpp (Plan 1) include <windows.h> unguarded -> per-platform sources needed for Linux/macOS; SDL_GetBasePath trailing separator; pause test timing; shutdown hang if guest never halts; windowed screens not visually verified.
Task 3: complete (commits 6c346a7..c547f63, review clean after 1 fix round)
PAUSED by user after Task 3 (resume next day): next = Task 4 (input), base c547f63.
RESUMED 2026-12-11. User: use local qwen4 more -> implementers must draft every function/test via local LLM and report call count. Task 4: dispatched implementer (haiku), base c547f63
Task 4: implementer DONE_WITH_CONCERNS 3a67554 (39 LLM calls; no hardware; mapper fed in window.cpp; defaults in input.cpp not config)
Task 4: review -> 1 Critical (no SDL_INIT_GAMEPAD), 3 Important (axis jitter steals last-used; rebind conflicts alphabetical; pads never closed). Minors deferred: task-4-review.md. Fix round 1 -> resume implementer.
Task 4: fix round 1/5 (4 addressed, 0 open; commits 3a67554..bac57c6)
Task 4: minor (deferred): capture compares key names case-sensitively (hand-edited config `q` vs `Q`) -> normalise on merge; touch_button never sets a 3DS button; no hardware check (no pads attached); other minors in task-4-review.md.
Task 4: complete (commits c547f63..bac57c6, review clean after 1 fix round)
Ruling R5a: 'Language' tab = config.game.variant (en/jp); change -> RestartRequired -> exit 3 -> launcher rebuilds — cost: none. Task 5: dispatched implementer (haiku), base bac57c6
Task 5: implementer DONE f6fbf10 (24 LLM calls; concerns: input suppression not enforced (no consumer yet), Esc during rebind closes overlay, THIRD_PARTY_NOTICES absent until T9)
Task 5: review -> 4 Important (width/height change detection inverted; Controls tab shows defaults not bindings; game input not suppressed while open; Esc/F1/Guide during capture or text focus also closes overlay). Exit-3 launcher path verified in T8. Fix round 1 -> resume implementer.
Task 5: fix round 1/5 (3 addressed, 1 open — gamepad row still shows default glyph after pad rebind; commits f6fbf10..05ddd8c). Minors: Width/Height lost without Enter; tick moves touch cursor while suppressed.
Task 5: fix round 2/5 (1 addressed, 0 open; commits 05ddd8c..3173600)
Task 5: minor (deferred): sliders save every drag frame; duplicated tab names/bound 6; raw hex live test; pad labels ignore ButtonLayout; Width/Height steppers removed; manual interactive checks not run (no pad; overlay open/close, rebind persistence).
Task 5: complete (commits bac57c6..3173600, review clean after 2 fix rounds)
Ruling R6a: build.py creates cache/<v>/; game --variant en without mods/ patch fails with phase 'patch' (T7 supplies the patch); SDK lib/ includes a game-main static lib so users compile only generated C — cost: CMake restructuring if wrong. Task 6: dispatched implementer (haiku), base 3173600
Task 6: implementer DONE 8290d4d (24 LLM calls; real jp build->M1 line passes; concerns: en exe reads assets code.bin not patched code; no SIGINT handling; win-clang SDK unusable by build.py)
Task 6: review -> C1 en exe loads JP code (fabstyle_game_main has no FAB_CODE_FILE); I2 unexpected exceptions give traceback, no JSON error line; I3 ensure_ascii=False + cp1252 pipe breaks non-ASCII paths; spec: no SIGINT cancel; missing patch reported as phase error. 8 minors deferred (task-6-review.md).
Ruling R6b: error lines are {"phase":"error", "failed_phase":<phase>, ...} (supersedes R6a's "phase patch") — launcher reads failed_phase — cost: none, T8 not built yet.
Ruling R6c: build.py copies the variant's code bin to cache/<v>/code.bin; game main defaults --code to <exe dir>/code.bin when present, else assets/exefs/code.bin — cost: romfs overlay for en still Plan 3+.
Fix round 1 -> resume implementer.
Task 6: fix round 1/5 (5 addressed, 0 open; commits 8290d4d..12b66a3)
Task 6: minor (deferred): cache hit doesn't require cache/<v>/code.bin (en could fall back to JP code); _CANCEL stays set; paths.cpp reopens namespace; dev en target may prefer stray code.bin; temp-dir extraction; win-clang SDK guard; .gitattributes. CARRY TO T8: on Windows the launcher must cancel build.py with CREATE_NEW_PROCESS_GROUP + CTRL_BREAK_EVENT (terminate() hard-kills and orphans clang).
Task 6: complete (commits 3173600..12b66a3, review clean after 1 fix round)
Task 7: dispatched implementer (haiku), base 12b66a3 (+ real --from local patch test and en end-to-end build test)
Task 7: implementer DONE d152afe (26 LLM calls; en end-to-end M1 line ok via local patch folder; concerns: no replace-success test; crash between renames leaves .old dir)
Task 7: review -> 1 Important (zip-slip bypass via drive-relative part 'C:evil'). Minors deferred: task-7-review.md (.old not restored; oversize download not stopped; zf.read in memory; missing retry/unicode/replace tests; copytree symlinks; dup _run helper). Fix round 1 -> resume implementer.
Task 7: fix round 1/5 (1 addressed + 5 minors done, 0 open; commits d152afe..75324af)
Task 7: minor (deferred): junctions pass is_symlink on py3.10; root folder not checked; recover_old_install raises bare OSError; NUL in names not rejected (containment holds).
Task 7: complete (commits 12b66a3..75324af, review clean after 1 fix round)
Ruling R8a: launcher always runs `<python> -I -m fabstyle_tools.build`; package (T9) must put fabstyle_tools inside the embeddable python; dev uses .venv python (editable install) — cost: T9 packaging detail.
Ruling R8b: launcher cancels with CREATE_NEW_PROCESS_GROUP + CTRL_BREAK, fallback TerminateProcess; build.py handles SIGBREAK too — cost: none.
Task 8: dispatched implementer (haiku), base 75324af
Task 8: implementer DONE 0262718 (40 LLM calls; E2E import+jp build to Ready ok; concerns: CTRL_BREAK from GUI w/o console likely fails (taskkill fallback); console subsystem; POSIX runner stub; dialogs/launch codes unchecked)
Task 8: review -> C1 dialog UTF-8 paths via ANSI (need u8path); I1 console subsystem; I2 CTRL_BREAK can't reach CREATE_NO_WINDOW child; I3 stop() doesn't kill, orphans on Quit, Back-after-Cancel double build; I4 wizard cfg vs app.cfg diverge; I5 download shows no progress/cancel. Minors: task-8-review.md.
Ruling R8c (supersedes R8b cancel mechanism): build.py gets a stdin watcher thread — stdin EOF (launcher closes the pipe) = cancel request; launcher puts the child in a Job Object with KILL_ON_JOB_CLOSE (kills whole tree incl. clang on hard stop/Quit), waits up to 5 s after closing stdin, then TerminateJobObject — cost: build.py must not be run with stdin closed by other callers (CLI users: only cancel when stdin is a pipe that hits EOF... use flag --cancel-on-stdin-eof passed by the launcher only).
Fix round 1 -> resume implementer.
Task 8: fix round 1/5 (5 addressed, 2 open — C1 remaining ANSI conversions wizard.cpp:248/main.cpp:296; NEW Critical: daemon stdin reader crashes interpreter at shutdown on success with --cancel-on-stdin-eof; commits 0262718..b76d97b). Minors: import argv lacks flag; bindings not refreshed after reload; stale progress text; startup errors to stderr in GUI exe.
Task 8: fix round 2/5 (2 addressed + 4 minors, 0 open; commits b76d97b..b996296)
Task 8: minor (deferred): POSIX ProcessRunner stub; E2E test doesn't pass --cancel-on-stdin-eof; real dialogs/download/game launch exit codes not exercised manually.
Task 8: complete (commits 75324af..b996296, review clean after 2 fix rounds)
Task 9: dispatched implementer (haiku), base b996296 (real packaged build from unicode temp dir required)
Task 9: implementer DONE 86b6528 (22 LLM calls; zip 104 MiB, unpacked 392 MiB; check_package passes; packaged build OK; headless fails from non-ASCII data dir: src/game/main.cpp:76 narrow .string() — game-side bug from T3)
Ruling R9a: the non-ASCII asset path bug (main.cpp:76 and any narrow path in loader/runtime) joins Task 9's fix loop as Important — it blocks the Review Focus end-to-end check this task owns — cost: none.
Task 9: review -> 2 Important (R9a non-ASCII: main.cpp:76 load_exheader(string), narrow argv --data/--assets/--code, .string() in messages; check_package passes missing/invalid path as clean). Minors: task-9-review.md. Fix round 1 -> resume implementer.
Task 9: fix round 1/5 (2 addressed, 0 open; commits 86b6528..de2913e)
Ruling R9b: llvm-mingw's Wine-derived LGPL-2.1 headers in toolchain/include are shipped unmodified as part of the toolchain (with their license in THIRD_PARTY_NOTICES); they are compile-time headers for the user's local build, our code stays MIT; no GPL component shipped — cost: if the user wants strictly permissive-only files, the toolchain would need a different sysroot (large change); tell the user.
Task 9: minor (deferred, FIX IN FINAL WAVE): src/ui/settings_ui.cpp:344 ctx.config_file.string() -> path_to_utf8 (non-ASCII data dir can throw in settings). Others: notices preface wording; generator not closed in check_package; u8path deprecated in C++20; SDL install into prefix root; CRLF in CMakeLists block.
Note: win-clang build/win-clang cache had empty CMAKE_CXX_FLAGS (no /EHsc) from an earlier agent's bad reconfigure; controller deleted CMakeCache.txt and reconfigured via scripts/build.cmd.
Controller verified: win-clang build + ctest 5/5 at de2913e after cache reset.
Task 9: complete (commits b996296..de2913e, review clean after 1 fix round)
Task 10: dispatched implementer (haiku), base de2913e (no tag push; version aligned to 0.1.0-preview; README.md:115 fix carried from T1)
Task 10: implementer DONE b862787 (21 LLM calls; acceptance en M1 OK; concerns: CI untested; actions tag-pinned; CI pytest only release files)
Task 10: review -> Critical: CI build fails on clean runner (FABSTYLE_PYTHON=.venv, no venv created before configure); Important: README says controller D-pad drives Circle Pad (wrong). Minors: task-10-review.md (pwsh steps hide failures; README calls tag current; workflow test is substring-based). Fix round 1 -> resume implementer.
Task 10: fix round 1/5 (2 addressed + 3 minors, 0 open; commits b862787..e4ebefd)
Task 10: minor (deferred): README.md:53 lists VS/clang-cl as build reqs (release uses win-mingw — clarify dev vs release); actions tag-pinned not SHA; ninja from runner image; manual-run version = branch name; CI headless ctest unverified; CI pytest only test_release_files.
Task 10: complete (commits de2913e..e4ebefd, review clean after 1 fix round)
ALL TASKS COMPLETE. Next: final whole-branch review (base 08f34ef..e4ebefd).
Final review: dispatched (opus), range 08f34ef..e4ebefd
Final review: ready with fixes. Important I1 cache key not checked by launcher; I2 os._exit on cancel leaves .download.part/.staging; I3 game.log never written; I4 settings_ui config_file.string(); I5 LGPL headers vs "no LGPL" constraint -> USER DECISION before tag; I6 packaged FabStyle.exe never run manually -> manual smoke test before tag. Fix-now minors: cache hit requires code.bin; CI run all game-free tools tests; consent text above Download + confirm; README step 5 wording; progress title during import.
Fix wave: dispatched ONE fixer (haiku) for I1-I4 + fix-now minors; I5/I6 go to the user at finish.
Fix wave: fixer DONE c61f707 (tests pass both presets; tools 135 / CI-like 109+26 skip; acceptance M1 OK)
Final re-review: all 9 addressed, none new Critical/Important. Residual (deferred): cancel exit code 1 vs 130 race; .staging may remain until next command if a file is open; tiny gap at download start — all cleaned at next start. FINAL REVIEW CLEAN (08f34ef..c61f707).
