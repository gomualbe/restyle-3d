# M2 open items (rulings and deferred findings)

Collected from the Plan 3 execution ledger and the final whole-branch review before the plan workspace was deleted. Input for M3/M4 planning.

## Rulings made during execution

- Ruling: qwen (local, mcp__houtini-lm__chat) writes ALL code and tests; haiku implementer only orchestrates (requests, paste verbatim, build, test, commit); reviewers opus — user instruction 2026-12-11 — cost: more qwen round-trips, possible slower tasks.
- Ruling R-P1: kernel gets `fab::kern::set_entry_resolver(GuestFunc (*)(uint32_t))`; main sets it to lookup_func, tests set their own — why: runtime must not depend on generated code — cost: one indirection.
- Ruling R-P2: T3 implements 0x2D/0x32 through hooks `fab::kern::set_ipc_hooks(connect_fn, request_fn)`; unset → UNIMPL SVC stop; T4 installs them — cost: none.
- Ruling R-P3: every hle test file (T5–T8) is added to the `hle_tests` executable created in T4 — cost: none.
- Ruling R-P4: hid takes `fab::hle::set_pad_source(std::function<PadSnapshot()>)` with PadSnapshot defined in src/hle/hid.hpp; T7 adds `input_snapshot()` in src/game/input; T8 wires them in main — cost: none.
- Ruling (T3 I5): no host aliasing. A shared memory block created without an address (HLE/service-created, addr 0) has NO guest mapping until the first MapMemoryBlock, which maps it at the caller's address and records that address as the block's guest address; HLE code reaches the block via that recorded address (accessor e.g. KSharedMemory::guest_addr()). Mapping an already-mapped block at a different address -> error result (not stop). App-created blocks map at their creation address. — why: only the app process maps blocks (services are host-side), so one guest mapping suffices; avoids a platform aliasing primitive — cost if wrong: a game mapping one block twice fails; add aliasing then.
- Ruling (T4): has_command default true defeats the strict UNIMPL policy (Global Constraint) -> enters fix loop: default must be false/explicit table. — why: strict mode is a spec requirement — cost if wrong: none.
- Ruling (T4): UNIMPL IPC line prints the full command header word (as read from cmdbuf[0]) in the cmd 0x%08X slot. — why: %08X implies the full word; header carries n/t for diagnosis — cost: cosmetic.
- Ruling (T4): hand-written install()/make_srv_service() accepted (disclosed glue). 0xD8E06406 vs 0xD88007FA deferred to Task 9 trace.
- Task 5: implementer partial (archive layer done uncommitted; IPC service missing). Ruling: resume same implementer to finish; safe_join must accept non-ASCII names (3DS paths are UTF-16) — reject only empty/'.'/'..' components, separators inside names, drive/absolute. — why: game filenames may be non-ASCII — cost: none.
- Ruling (T5 I8): the game reads RomFS as one level-3 image via OpenFileDirectly(archive 0x3, binary lowpath) and parses it itself. We serve a level-3 RomFS image BUILT by our own C++ builder (fab::hle::build_romfs_image(base_tree, overlay_or_empty, out_path)) from the extracted tree + (en only) mods overlay, cached at <data>/cache/romfs_<lang>.bin, rebuilt when the sorted (relpath,size,mtime) list hashes differently (hash stored beside it). Format from public format knowledge only (3dbrew-style: header 0x28, dir/file hash tables, metadata, data aligned 0x10). Test: build from a tiny tree, then parse it back with a small reader in the test and find each file's bytes; overlay replaces a file. — why: SDK never asks fs:USER by filename; rebuilding keeps the overlay model of the spec — cost if wrong: Task 9 trace shows a different access pattern; builder stays useful.
- Ruling (T5): RomFS builder byte-by-byte in-memory build enters round 2 — full RomFS is hundreds of MB, first boot must stay usable — stream file data in chunks (e.g. 1 MiB) to the output file; metadata may stay in memory. Empty dirs dropped -> deferred minor.
- Ruling (T7): PadSnapshot gains touch fields (bool touching, u16 x, u16 y in bottom-screen 320x240 coords); input_snapshot() maps the existing pointer/mouse input to them if the input side has it, else touching=false. — why: game is touch-driven — cost: none.
- Ruling (T8 I4/I5): one process-wide stop path: any stop (guest thread ExitProcess/fault/UNIMPL/Break, M2 line, window close, language-change restart=3) sets a stopping flag + code once (first wins), guest threads park at their next kernel entry/safe point, main flushes logs and ends with std::_Exit(code). Window close requests stop with code 0. — why: deterministic exit codes, no static-destructor races — cost: no destructor cleanup at exit (acceptable; saves are written synchronously by fs).
- Ruling (T8 I6): keep the one the brief names (if unclear keep the hle FrameCounter, tested) and delete the other; production uses it.
- Ruling (T9): orchestrator is Sonnet (trace-driven debugging needs judgment); qwen still writes all code. — cost: more Claude usage than Haiku.
- Ruling (final I4): follow spec — system language 0 (Japanese) for both jp and en. — why: spec/plan say so; the game is Japanese-only and the en patch replaces JP text — cost: none.
- Ruling (final I3): host writes to guest memory that the guest accesses with LDREX/STREX (GSP queue header) must clear every guest thread's exclusive monitor (global monitor invalidation) after the write. — why: matches hardware semantics for other-agent writes — cost: possible extra STREX retries.
- Ruling (final residual b): jp exe gets en overlay when config.ini variant=en (Task 8, main.cpp:169) — real, violates Global Constraint; not fixed in the single fix wave — surfaced to user at finishing; fix = variant baked into generated tables, config mismatch = error.
- Ruling (final residual I6/M2): M2 completion criterion met only literally (thread 3 GSP relay); main thread 1 blocks forever on dsp interrupt event (pipe 2 never written). Next item: HLE dsp pipe-2 init reply + event signal + ~4.9 ms periodic tick (~100-200 lines). Surfaced to user.
- Ruling (final residual c): I3 monitor-clear leaves a narrow window + excl_valid data race — deferred to M3 (host takes the run slot before push, or CAS-based STREX).
- Ruling (fix V): each exe's variant is fixed at build time (compile definition per FabStyleGame_<v> target); main uses it for fs roots, overlay, cache name, language; config.ini [game] variant only picks which exe the launcher starts — a mismatch prints one stderr warning, not an error — why: launcher already chooses the exe from config; running a dev exe directly must still work — cost if wrong: silent mismatch only warned.
- Ruling (fix V r1): variant comes from the generated C, not from a compile definition on main.cpp: each generated dir gets variant.c defining `const int fab_game_variant_en = 0|1;` (written by cmake/generate.cmake from VARIANT and by fabstyle_tools.build run_game from --variant); main.cpp reads `extern "C" const int fab_game_variant_en;`; remove FAB_GAME_VARIANT_EN defines and the TODO. — why: both build paths (repo CMake, end-user SDK build) compile the generated dir per variant — cost: one extra file in generated dir.
- Ruling (fix V r2): fix the GuestRunner lifetime bug now (register in start(), compare_exchange clear on exit, hook stays) + minors 1 and 2; minor 3 deferred — why: deterministic test failure on clang blocks a clean merge — cost: one small round.

## Deferred minors from task reviews

- Task 1: minor (deferred): non-x86 fegetenv dead code (kthread.cpp:16-20); Rec/KThread never freed after exit (scheduler.cpp:259-268,287-299); RED step skipped (process)
- Task 1: minor (deferred): block_current doc wrong about lock (caller must NOT hold g_mu) -> carried to Task 2; stale pending wake (timeout after signal) -> Task 2 must add cancel/generation; safe_point comment overstates rotation; with_kernel_lock test does not prove overlap; spawn lambda still uses *g_recs[kt]
- Task 2: minor (deferred): arbitrate from host thread returns InvalidEnum (wrong kind); arbiter tests add handles before run_guest reset; Pulse with blocked waiter untested
- Task 2: minor (deferred): race test lacks exactly-one-wake assertion (kernel_objects_test.cpp:199-223); block_current doc "re-acquires" wording; TimerThreadGuard detach + notify during static destruction (UB window)
- Task 3: minor (deferred): WaitSyncN count 0 returns InvalidHandle; shared page selector flip unlocked with two writers; reused TLS slots not zeroed; app_mem_type default 1/64MiB to check
- Task 4: minor (deferred): add_static_buffer does not mask id/size fields
- Task 5: minor (deferred): RomFS builder: source read errors ignored, copy not capped at size, trailing padding, empty dirs dropped; Windows reserved names not rejected
- Task 6: minor (deferred): stale dsp test name, RecvData comment lost
- Task 7: minor (deferred): raw touch entry valid flag at 0xC0 not written
- Task 8: minor (deferred): 300ms post-test isolation sleeps; stop flag not cleared between tests; spin test one round per process
- Task 9: minor (deferred): ndm 0x14/0x15 misnamed (OverrideDefaultDaemons/ResetDefaultDaemons) in note/test/commit; err:f fatal exits 4 not 5, partial decode, test bypasses dispatch; INTERP fallback 0x00121180 (literal-pool function pointer missed by discovery -> extra_starts or literal pool scan); tests build ~1GB RomFS cache per temp dir
- Fix V: minor (deferred): clang warns on extern-with-initializer in variant.c; no en-side variant test; narrow window if non-main guest thread in on_safe_point after runner destroyed; build.py run_game not run end-to-end with real toolchain.
- Fix D: minor (deferred, M4): intermediate mix size should be 0xA00 words not 0x5A0; DSP config 0x60 may be short; note total says 0x1700/end 0x9700 but table sums 0x13DA/end 0x93DA; sizes unverified (3dbrew 403); DSP RAM conversion base 0x1FF40000 vs 0x1FF00000; ticker restart-after-stop race; ControlArchive writes no output; mixed indentation dsp.cpp; mixed line endings in new tests.

## Final review: new minors and triage


### Minor (new in this review)

1. `src/runtime/kernel/svc.cpp:330` (Break) and `src/hle/stubs.cpp:179` (err:f) stop with exit 4. Both are guest-side failures; 5 (guest fault) fits the exit-code contract. Fix them together with the deferred err:f minor.
2. `svc.cpp:195-198` + `guest.cpp:96-98`: ExitThread on the main guest thread ends the process with exit code 0x7E ("thread exit"). Map it to a normal halt, or keep the process alive while other threads run.
3. `guest.cpp:112`: "guest returned to host" sets the status directly and bypasses `report_process_stop`. `stop_requested()` stays false and other guest threads never park. This is harmless with `_Exit`, but it is not the single path the ruling asked for.
4. `frame_loop.cpp:23`: any GSP-event wake counts, including GX completions (once those are signalled), not only VBlank. Count only when the queue had a VBlank pushed since the last wake.
5. HID updates at 59.83 Hz from the vblank loop (`frame_loop.cpp:73-74`). The plan says a timer every 4 ms (about 234 Hz). Record it or move it to its own timer (input milestone).
6. IPC buffer access is inconsistent: `find_static_buf`/`find_mapped_buf` are local to `fs_user.cpp:102-120`, `cfg.cpp:115` loops raw, `gsp.cpp:181-215` indexes positionally, and kind uses the magic 0x100+perm. Move typed helpers into `ipc.hpp` (`Buf::is_mapped()`, `find_static(id)`, `find_mapped(index)`).
7. `HandleTable::close` (`handles.cpp:88-91`) runs the object's destructor under `mu_`. Move the `shared_ptr` out and release it after unlocking, so a future destructor that touches locks cannot invert the order.
8. Config memory and the shared page are mapped writable (`sysmem.cpp:41-42`). The spec says read-only for the guest.
9. `UnmapMemoryBlock` (`svc.cpp:651-666`) clears `guest_addr` without the gsp/hid mutexes, so the vblank thread can write to a just-unmapped page and crash on a host thread with no stop message. Take the owner service's lock, or check the mapping under it.
10. RomFS cache write is not crash-safe (`romfs_builder.cpp:340-368, 412-457`). It writes in place and keeps a stale sidecar until success. If only the image was deleted and the build is interrupted, the next boot accepts a partial image. Write to `.tmp`, delete the sidecar first, then rename.
11. The build cache key (`tools/fabstyle_tools/build.py:33-35, 263-267`) has no recompiler/emitter version. The `emit.py` fix in 20c696f only invalidates caches through the incidental `build.json` change.
12. `rotate_if_eligible_locked` comment (`scheduler.cpp:255-257`) says "strictly more important", but the code rotates on equal priority too (which is correct).
13. Commit trailers: c784c78, d655e34 and 2a12992 say "Claude Haiku 5.5"; c582a94 and 20c696f have no Co-Authored-By. This is process only; fix it if the merge is a squash, otherwise leave it.

## Triage of deferred minors and rulings (ledger)

| # | Item (ledger) | Verdict |
|---|---|---|
| T1 | non-x86 `fegetenv` dead code (kthread.cpp) | later: Linux/macOS port |
| T1 | Rec/KThread never freed after exit | later: M4 (audio/thread churn) |
| T1 | RED step skipped | process note, no action |
| T1 | block_current doc wrong about lock | resolved (scheduler.hpp:37-45 now correct) |
| T1 | stale pending wake (timeout after signal) | resolved (gen-tagged timers, handles.cpp:184-200) |
| T1 | safe_point comment overstates rotation; with_kernel_lock overlap test; spawn uses `*g_recs[kt]` | later: M3 (cleanup pass) |
| T2 | arbitrate from host thread returns InvalidEnum | later: M3 |
| T2 | arbiter tests add handles before reset; Pulse with blocked waiter untested | later: M3 |
| T2 | **race test lacks exactly-one-wake assertion** (kernel_objects_test.cpp:197-223) | **fix before merge**: Review Focus 4 explicitly requires "wakes once". A double wake would leave a stale pending wake that the loop counts as a timeout, and the test still passes. Assert no pending wake after each iteration (test hook), or time the next wait. |
| T2 | block_current "re-acquires" wording | later (doc) |
| T2 | TimerThreadGuard detach during static destruction | later: M3 (exe uses `_Exit`; tests only) |
| T3 | ControlMemory FREE needs exact base/size | later: M3 |
| T3 | WaitSyncN count 0 returns InvalidHandle (hardware: timed sleep) | later: M3, or when a trace hits it |
| T3 | GetResourceLimit returns a KEvent | later: M3 |
| T3 | SleepThread allocates a handle per sleep; WaitSync1 writes r1 | later |
| T3 | shared page selector flip with two writers | later: M3 |
| T3 | reused TLS slots not zeroed | later: M4 (thread churn); no reuse in M2 |
| T3 | app_mem_type default 1/64 MiB unchecked | later: M3 |
| T3 | BOM in kernel_svc_test; QueryMemory not tested through SVC | later |
| T4 | PXI descriptors misparsed | later: M4 (dsp/ldr use) |
| T4 | ConnectToPort unknown-port result 0xD8E06406 vs 0xD88007FA | later: M3 (trace never hit it) |
| T4 | has_command default / UNIMPL header | resolved (rulings applied) |
| T4 | assertions that check nothing ("nope" word, local var) | later: M3 test cleanup |
| T4 | malformed/oversized requests fail silently | later: M3 (spec anti-goal "no silent errors": log a line) |
| T4 | GetServiceHandle name length ignored; copy vs move descriptor; stale comments; test hygiene | later |
| T4 | add_static_buffer does not mask id/size | later |
| T5 | M1 Close-handle (no action); M2 overlay via IPC test; M3 move descriptor; M6 linkage; M7 includes/comments | later |
| T5 | M4 fs result codes guessed; M5 CreateDirectory creates parents; M9 OpenFile create unchecked | later: save milestone (first-boot formatting) |
| T5 | M8 Windows reserved names / trailing dot-space | later: release hardening (cannot escape the root) |
| T5 | RomFS read errors ignored, copy not capped, padding, empty dirs dropped | later: release hardening (together with new Minor 10) |
| T6 | AppletUtility word 2; NotifyToWait extra word; CPU limit default; APT result codes | later: M3 |
| T6 | DSP DRAM formula; WriteProcessPipe id; country block; GetLockHandle leak | later: M4 (audio) |
| T6 | stale dsp test name, RecvData comment lost | later |
| T7 | circle-pad direction bits; gyro coefficient; calibrate param payload; raw touch valid flag 0xC0; `last_tick` unused | later: input milestone (needs I2 first) |
| T7 | game -> hle header dependency | accepted (R-P4) |
| T8 | **TriggerCmdReqQueue completions do not signal the event** | later: M3. First M3 task; I6/new Minor 4 must be revisited with it. |
| T8 | MemoryFill width; prio 0x30 hardcoded; title_id not to fs | later: M3 |
| T8 | 300 ms isolation sleeps; stop flag/recs not isolated between tests; secondary-halt path untested; FrameLoop not tested through `svc_dispatch` | later: M3. Note: `Scheduler::reset_for_tests` destroys Recs whose detached threads are still in `cv.wait` (UB); leak them instead. |
| T8 | `set_process_stop_sink` never cleared | later (exe never destroys the runner) |
| T8 | BOM in frame_loop.hpp; mid-file `import re` | later |
| T9 | ndm 0x14/0x15 misnamed in note/test/stub comment | **fix before merge**: the trace note is the stated authority for later tasks; rename to OverrideDefaultDaemons/ResetDefaultDaemons (commit message stays). |
| T9 | err:f exits 4, partial decode, test bypasses dispatch | later: M3 (fix the exit code with new Minor 1) |
| T9 | INTERP fallback 0x00121180 | later: M3 (literal-pool candidate starts) |
| T9 | **~1 GB RomFS per temp dir** | **fix before merge** (I7) |
| Rulings | R-P1..R-P4, T3 I5, T4 x3, T5 safe_join/I8/streaming, T7 touch, T8 stop path/FrameCounter, T9 Sonnet | implemented as ruled, except R-P4's wiring (I2) |

Promoted to fix before merge: 3 (T2 race-test single-wake assertion, T9 ndm naming, T9 RomFS test cost).

## Declined to judge

- Exact 3dbrew correctness of every service command layout and result code: the per-task reviews checked these, and I only spot-checked SVC register layouts (CreateThread, SetTimer, ArbitrateAddress, WaitSync1/N: correct).
- Host stack size for guest threads (`std::thread` default): this predates the branch (M1 design).
- Linux/macOS portability of `cmd /c mklink` in tests: the plan targets Windows first.
- Performance of the 1 MiB-chunk RomFS build: the spec puts performance out of scope beyond "reasonable".

## Assessment

**Ready to merge: With fixes.**

The kernel, IPC and stop path are coherent across tasks, and the M2 criterion is met literally.

Fix before merge:
- I1 (pause leaks secondary threads), I2 (input never published) and I3 (host/guest race on the GSP queue). These are real cross-task defects the per-task reviews could not see.
- I4 and I5: unruled spec deviations. Each needs a fix or a ledger ruling.
- I6: record evidence that the main thread, not just the relay thread, is alive.
- I7 and the two other promoted minors: small test and doc fixes.

## Final re-review notes

# Final re-review: fix wave 466e6b7..6f20999 (plan3-m2-kernel)

Reviewer: Opus, read-only, one pass over review-466e6b7..6f20999.diff plus spot reads of main.cpp, gsp.cpp, arm_exec.h, CMakeLists.txt and the trace note. No Citra/Azahar.

## Finding Verdicts

- **I1 pause leaks secondary threads**: ADDRESSED. `guest_control.cpp:35` is now a process-wide `std::atomic<void(*)()>`, with an acquire load in `fab_safe_point`. The new test in `game_shell_test.cpp` has two secondary threads spin on `fab_safe_point` on their own while main blocks. They freeze on pause and advance on resume.
- **I2 host input never reaches HID**: ADDRESSED. `input.cpp` adds `input_frame()` (tick + `input_publish(mapper.state())`). `window.cpp:199` calls it every frame, and the state is neutral while suppressed. The input_test covers key, stick and suppressed->neutral.
- **I3 VBlank host thread vs guest LDREX/STREX**: ADDRESSED as ruled ("Ruling (final I3)"). `gsp.cpp:345` calls `Scheduler::clear_exclusive_monitors()` (`scheduler.cpp`, sets every Rec's `kt->ctx.excl_valid = 0` under `g_mu`) after the queue writes. The test checks that LDREX, then vblank, then STREX fails. See check (c) for the remaining window.
- **I4 en reports English**: ADDRESSED per "Ruling (final I4)". `config.hpp:16-19` `system_language_for()` returns 0 for both, and `main.cpp:191` uses it. platform_test covers it.
- **I5 no code SHA-256 check (+ rotation log)**: ADDRESSED. The new `sha256.cpp` is tested against known vectors. `emit.py` emits `g_code_sha256`. `main.cpp:134-138` exits 6 with a "does not match" message, covered by a pytest with a flipped byte. The `SCHED thread N first time-slice rotation` line is logged once per thread (kernel_svc_test).
- **I6 M2 evidence does not show the main loop**: ADDRESSED as an evidence task. The gap it describes is CONFIRMED, not closed. `m2-boot-trace.md` (section "Main-thread liveness") shows thread 1 makes 243 SVCs, all during boot. Its last request is dsp SetSemaphore 0x00070040, then it blocks in `WaitSynchronizationN([0x27], infinite)`. 0x27 is the KEvent it created just before dsp RegisterInterruptEvents 0x00150082. All 120 counted waits come from thread 3 (GSP relay). M2 holds only by the literal criterion. The ledger still needs a controller line on this (see (a)).
- **I7 ~1 GB RomFS per temp dir**: ADDRESSED. There is a new `--cache DIR` option. The session fixture `romfs_cache_root` in `conftest.py` is removed by `rmtree` at session end, and test_boot en, test_build and the non-ASCII test use it.
- **Promoted: race test exactly-one-wake**: ADDRESSED. `kernel_objects_test.cpp:214` runs `CHECK_FALSE(has_pending_wake_for_tests())` after `t.join()` on each of the 1000 iterations, so a late second wake would be caught.
- **Promoted: ndm 0x14/0x15 naming**: ADDRESSED. They are now OverrideDefaultDaemons/ResetDefaultDaemons in the stubs.cpp comment, the hle_misc_test name and the trace note.

## Extra checks

### (a) DSP interrupt event (I6)
The trace note confirms that thread 1 is parked on the event registered through RegisterInterruptEvents, and that the M2 line comes from thread 3.

3DS DSP ABI (3dbrew conventions):
- `RegisterInterruptEvents(handle, interrupt, channel)` binds an event to one DSP interrupt source. interrupt 2 is a pipe interrupt, and channel is the pipe number. The SDK audio init uses pipe 2, the audio pipe.
- The dsp sysmodule signals that event when the DSP firmware raises the interrupt for that pipe, which happens when the DSP has written data into the pipe for the ARM11 to read.
- Init sequence:
  1. LoadComponent, register the event, set up the semaphore.
  2. WriteProcessPipe(2, command "initialize").
  3. Wait on the event. The DSP replies in pipe 2 with a word count followed by the DSP-RAM addresses of the shared audio structures.
  4. Read the reply with GetPipeReadableSize / ReadPipeIfPossible(2).
- After that, the DSP raises its interrupt (and the semaphore event) once per audio frame: 160 samples at about 32.7 kHz, roughly 4.9 ms.

Minimal correct HLE:
- In dsp, record the event per (interrupt, channel).
- When WriteProcessPipe(2) carries the init command, queue a canned pipe-2 reply: the count plus the addresses of the structure table in the two shared-memory halves of DSP RAM. Make GetPipeReadableSize/ReadPipeIfPossible return it, and signal the registered event under the kernel lock.
- On the shutdown command, signal again.
- To keep the audio thread moving, also signal the pipe/semaphore event on a periodic tick of about 4.9 ms. A timer thread can do this, or the vblank thread as a rough approximation.

Size: small to medium. Roughly 100-200 lines in `src/hle/dsp`: a pipe buffer, an event map, a canned address table and a tick hook, plus 2-3 tests. No DSP firmware or audio mixing is needed for the thread to proceed. After it unblocks, the next stop will probably be the game reading or writing the shared DSP structures, which belongs to M4.

### (b) Variant source for the jp exe
**Important (outside the fix diff; dates from 5491b10, Task 8).** The variant comes from `config.ini [game] variant`, default `En` (`config.hpp:50`). Neither exe has a variant baked in (`main.cpp:254` passes `cfg.game.variant`). So `FabStyleGame_jp.exe`, run with a default or missing config:
- sets `roots.romfs_overlay = dirs.mods/0004000000071D00/romfs` (`main.cpp:169-170`), so the English RomFS overlay is applied on top of jp code whenever that folder exists;
- writes and reads `romfs_en.bin` (`main.cpp:174`).

This breaks the global constraint "RomFS overlay mods/0004000000071D00/romfs applies to en only". Language is no longer affected: after I4 both variants report 0. The end-user launcher is not affected, because it builds the exe for the variant in its config (`wizard.cpp:197`). The dev exes, `test_boot_jp` (no `--data`, default data dir) and any hand-run jp exe are. The reverse also holds: the en exe with `variant = jp` runs English code without the English RomFS.

Fix: bake the variant into the generated tables, next to `g_code_sha256` (for example a `g_variant` string from emit.py, or a `-DFAB_VARIANT` define per exe target). Use it for fs roots and the cache name. Treat a config mismatch as an error or a warning, never as an override.

### (c) Monitor-clear window (I3)
The fix closes only one ordering: guest LDREX, then the host write and clear, then guest STREX, which now fails. Two windows remain, because the host runs concurrently with the guest thread that holds the run slot:
1. **Guest STREX between `push_interrupt` and `clear_exclusive_monitors()`** (`gsp.cpp:338-345`). The window also covers STREX's own check-then-store (`arm_exec.h:652-662`: it reads `excl_valid` and the address, then stores). STREX succeeds and overwrites the host's count, so the VBlank entry is lost. This is the original I3 defect with a narrower window.
2. **The host RMW in `push_interrupt` (`gsp.cpp:58-69`) is still a plain read-then-write of bytes 0/1.** A guest pop that commits between the host's read and its write gets undone: the host writes `count+1` computed from the old count, so an entry is duplicated or the queue is corrupted. The ruling does not cover this direction.

Also, `excl_valid` is a plain `uint32_t` written from the vblank host thread while the guest thread reads it without `g_mu`. That is a C++ data race (UB). In practice it works because the guest reads it through `ctx` memory.

Severity: the ruling accepts the remaining risk, so this does not block the merge. Record it as **Important for M3**: these will be intermittent lost or duplicated VBlank entries. A complete fix needs a scheduler API that lets a host thread take the run slot, with the push+clear done while holding it (original I3 fix (b)). Alternatively, make STREX a host CAS and push_interrupt a 32-bit CAS loop (fix (a)).

## New Breakage in the Fix Diff

None at Critical/Important level.
- Minor: `has_pending_wake_for_tests()` and `clear_exclusive_monitors()` both walk `g_recs` under `g_mu`, which is fine. But `clear_exclusive_monitors` writes another thread's `ctx` (see the data race in (c)).
- Minor: `g_sched_log_installed` (svc.cpp:906) uses static-init registration. If svc.o is not linked (stubbed tests), the rotation lines are silently dropped. This is intended and documented.

## Out-of-Scope Observations

- (b) above: Important. Dates from Task 8 and was surfaced by the I7 concern.
- The note's "Next step" puts DSP signalling in M3/M4. The ledger has no line yet that records M2 as met only by the literal criterion, with DSP interrupt signalling as the unblocker.

## Verdict

**Fix round:** All findings addressed. No new Critical/Important breakage in the fix diff.

Open for the controller:
- (b) variant/overlay: Important, pre-existing. Fix before merge, or record a ruling.
- I6: add a ledger ruling for M2 by the literal criterion, plus a DSP-signalling item.
- (c) I3 residual race: Important for M3, accepted by the ruling.
