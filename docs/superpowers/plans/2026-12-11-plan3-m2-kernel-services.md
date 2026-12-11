# Plan 3 — M2 Kernel and Base Services Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Give the recompiled game an HLE kernel and the base 3DS services so that both variants boot to their main loop and perform 120 VBlank waits headless.

**Architecture:** The kernel lives in `src/runtime/kernel/`: handle table, sync objects, a scheduler where each guest thread is a host thread and one big lock lets one run at a time, and the SVC table. IPC services live in `src/hle/`, each a C++ class that decodes the TLS command buffer. Work is test-first per kernel piece and per service, then a game-driven boot loop that implements whatever the real ROM asks for next.

**Tech Stack:** C++17, CMake/Ninja (presets `win-clang` dev via `scripts/build.cmd`, `win-mingw` release), doctest, pytest, SDL3 (timers only through the standard library: `std::thread`, `std::condition_variable`, `std::chrono::steady_clock`).

**Spec:** `docs/superpowers/specs/2026-12-11-m2-kernel-services-design.md`, which extends `docs/superpowers/specs/2026-12-10-fabstyle-pc-port-design.md` (sections 5.3, 5.4, milestone M2).

## Global Constraints

- License MIT. **No GPL code; never read, adapt or consult Citra/Azahar or any GPL source.** Sources allowed: 3dbrew.org documentation, the game's observed behaviour, general knowledge.
- Do not patch the game code or skip waits for this game specifically; any unavoidable exception is logged and recorded in the ledger.
- Runtime and services are C++17; guest memory only through `MEM_READ*/MEM_WRITE*/MEM_PTR` (`include/fabstyle/mem.h`). Guest pointers are `uint32_t`.
- No new Windows-only code outside `src/platform` and the existing Windows-only files (`fault.cpp`, `memory.cpp`). Threads, locks and timers use the C++ standard library.
- Never modify `original_assets/`; never commit ROM data, `original_assets/`, `patch/`, `mods/`, `build/`, `dist/`, `third_party/`, generated C or `.superpowers/`. Tests needing the real dump skip when it is missing.
- New libraries that the game executable links must be added to `FAB_SDK_LIBS` in `CMakeLists.txt` (the SDK the end user's machine links against).
- Exit codes unchanged: 0 halt/quit, 3 restart through launcher, 4 unimplemented (instruction, SVC, or strict-mode IPC), 5 guest fault.
- Strict mode (tests, `--headless` default): unknown SVC → `UNIMPL SVC 0x%02X at 0x%08X`, unknown IPC → `UNIMPL IPC <service> cmd 0x%08X at 0x%08X`, exit 4. Tolerant mode (window default): unknown IPC logs the same line and answers result `0xD900182F`; unknown SVC always stops, in both modes.
- System tick rate 268111856 Hz; VBlank 59.83 Hz; app thread priorities 0x18–0x3F, lower number = higher priority; time-slice rotation after 2 ms of continuous run at a safe point, only to a ready thread of equal or higher priority.
- Saves are shared by `jp` and `en`: SaveData `<data>/saves/savedata/`, ExtSaveData `<data>/saves/extdata/<id as 16 hex digits>/`.
- RomFS: `<data>/assets/romfs` (or `--assets <dir>/romfs`), overlaid by `<data>/mods/0004000000071D00/romfs` when the variant is `en` (file in the overlay wins).
- IPC header: `(cmd_id << 16) | (normal_words << 6) | translate_words`; command buffer at TLS + 0x80. Command IDs come from 3dbrew; the values listed in this plan are the expected ones, and the 3dbrew page plus the `--trace-svc` output of the real game are the authority if they differ.
- Workflow: implementers draft every function and test with the local model `qwen4-35b-a3b` (`mcp__houtini-lm__chat`, small single-function requests) and report the call count; reviewers are Opus.

## Review Focus

1. A guest thread halting or faulting while other guest threads are blocked in waits: the whole process must still end with the right exit code (headless) or show `faulted` (window), never hang. → Task 8 test `test_secondary_thread_halt_ends_process`.
2. Guest file paths with `..`, absolute or drive-relative parts, or empty components in fs:USER: must be rejected with an fs error, never touch a host file outside the archive root. → Task 5 test `fs path escape rejected`.
3. A non-ASCII data folder (already a release requirement): RomFS, saves and logs must work from `C:\Prova Città\data`. → Task 5 test `archives under non-ascii root`.
4. A wait with timeout racing its signal (signal arrives at the timeout instant): exactly one outcome, the thread wakes once, the result code matches the outcome. → Task 2 test `timeout vs signal race`.
5. Opening the settings overlay while the guest is mid-boot with several threads: pause must not deadlock the kernel lock or the VBlank timer, and resume continues. → Task 8 test `pause with secondary threads`.

---

### Task 1: Scheduler, kernel lock and guest threads

**Files:**
- Create: `src/runtime/kernel/scheduler.hpp`, `src/runtime/kernel/scheduler.cpp`, `src/runtime/kernel/kthread.hpp`, `src/runtime/kernel/kthread.cpp`
- Modify: `CMakeLists.txt` (runtime glob must include `src/runtime/kernel/*.cpp`; add `tests/cpp/kernel_sched_test.cpp` to `fabstyle_tests`)
- Test: `tests/cpp/kernel_sched_test.cpp`

**Interfaces:**
- Produces (namespace `fab::kern`):
  - `struct KThread { uint32_t id; int32_t priority; int processor; CPUContext ctx; uint32_t mxcsr; /* host thread, state */ };`
  - `class Scheduler { public: static Scheduler& get(); void reset_for_tests(); KThread* current(); void adopt_current(KThread*); /* calling host thread becomes `t` and takes the lock */ void block_current(); /* releases lock, sleeps until wake(), reacquires */ void wake(KThread*); void yield(); /* svcSleepThread(0) */ void safe_point(); /* time-slice rotation, 2 ms */ void exit_current(); KThread* spawn(int32_t prio, int processor, std::function<void(KThread*)> body); };`
  - `CPUContext* fab_current_ctx();` (extern "C") — thread-local current context; used by the fault handler and svc code.
- Handoff rule: when the running thread blocks/yields/exits, the lock goes to the highest-priority ready thread (FIFO among equal); on handoff save/restore MXCSR per thread and set `ctx.excl_valid = 0` for the thread being resumed.

- [ ] **Step 1: Write the failing tests** in `tests/cpp/kernel_sched_test.cpp`: `only one guest thread runs at a time` (two spawned threads increment a shared counter inside a critical section guarded by an assertion flag, 10000 iterations with yields); `higher priority wakes first` (three threads blocked, woken together, record order = by priority then FIFO); `yield to equal priority` ; `time slice rotates a spinning thread` (thread A spins calling `safe_point()` until B sets a flag; B must run within 50 ms); `rotation never goes to lower priority`; `excl_valid cleared on switch`.
- [ ] **Step 2: Run** `scripts\build.cmd` then `ctest --preset win-clang -R fabstyle_tests` — expect FAIL (missing symbols).
- [ ] **Step 3: Implement** scheduler with one `std::mutex` + per-thread `std::condition_variable` and a ready queue ordered by (priority, sequence). `safe_point()` is called from `fab_safe_point()` (hook it in `src/runtime/guest_control.cpp` so the existing pause hook still runs first).
- [ ] **Step 4: Run tests** — expect PASS on `win-clang`; also `cmake --build --preset win-mingw` + `ctest --preset win-mingw`.
- [ ] **Step 5: Commit** `kernel: scheduler, big lock and guest threads`.

### Task 2: Handles, sync objects and waits

**Files:**
- Create: `src/runtime/kernel/objects.hpp`, `src/runtime/kernel/objects.cpp`, `src/runtime/kernel/handles.hpp`, `src/runtime/kernel/handles.cpp`
- Test: `tests/cpp/kernel_objects_test.cpp`

**Interfaces:**
- Consumes: Task 1 `Scheduler`, `KThread`.
- Produces:
  - `class KObject` (ref-counted, `virtual bool should_wait(KThread*)`, `virtual void acquire(KThread*)`), subclasses `KEvent(ResetType)`, `KMutex`, `KSemaphore(init, max)`, `KTimer(ResetType)`, `KAddressArbiter`, `KSharedMemory(addr, size, owner_perms, other_perms)`; `KThread` also becomes waitable (signalled on exit).
  - `enum class ResetType { OneShot = 0, Sticky = 1, Pulse = 2 };`
  - `class HandleTable { uint32_t add(std::shared_ptr<KObject>); std::shared_ptr<KObject> get(uint32_t); bool close(uint32_t); }` with pseudo-handles `0xFFFF8000` (current thread) and `0xFFFF8001` (current process).
  - `uint32_t wait_sync_n(const uint32_t* handles, int32_t n, bool wait_all, int64_t timeout_ns, int32_t* out_index);` returns result: `0` success, `0x09401BFE` timeout, `0xD8E007F7` invalid handle.
  - `uint32_t arbitrate(KAddressArbiter&, uint32_t addr, uint32_t type, int32_t value, int64_t timeout_ns);` types 0 Signal, 1 WaitIfLessThan, 2 DecrementAndWaitIfLessThan, 3 WaitIfLessThanTimeout, 4 DecrementAndWaitIfLessThanTimeout (value -1 on Signal = all).

- [ ] **Step 1: Failing tests**: event oneshot/sticky/pulse semantics; mutex recursive lock count and release by non-owner → error `0xD8E0041F`; semaphore count and max; `wait_all` waits for every handle; `wait_any` returns lowest signalled index; timeout 0 polls; `timeout vs signal race` (Review Focus 4: 1000 iterations, signal on another thread at the deadline, each iteration yields exactly one of {success, timeout} and the thread wakes once); arbiter signal wakes N waiters in priority order; invalid handle.
- [ ] **Step 2: Run, expect FAIL.**
- [ ] **Step 3: Implement**; timeouts use `steady_clock` and a single timer thread (also used by `KTimer`) that calls `Scheduler::wake` under the lock.
- [ ] **Step 4: Run tests on both presets, expect PASS.**
- [ ] **Step 5: Commit** `kernel: handles, sync objects, waits and address arbiter`.

### Task 3: SVC table, memory and system state

**Files:**
- Create: `src/runtime/kernel/svc.cpp`, `src/runtime/kernel/memory_mgr.hpp`, `src/runtime/kernel/memory_mgr.cpp`, `src/runtime/kernel/sysmem.cpp` (config memory and shared page)
- Delete: `src/game/svc_trap.cpp` (the M1 trap; `svc_dispatch` now lives in `svc.cpp`)
- Modify: `CMakeLists.txt` (`fabstyle_game` sources), `include/fabstyle/dispatch.h` comment only
- Test: `tests/cpp/kernel_svc_test.cpp`

**Interfaces:**
- Produces:
  - `extern "C" void svc_dispatch(CPUContext*, uint32_t imm, uint32_t pc)` — calls `fab_safe_point()`, logs when `fab::kern::g_trace_svc` is set (`SVC 0x%02X <name> -> 0x%08X`), dispatches by number, writes results to r0.. per 3dbrew.
  - SVCs the game uses (from the recompiled code): `0x01` ControlMemory, `0x03` ExitProcess, `0x08` CreateThread, `0x09` ExitThread, `0x0A` SleepThread, `0x13` CreateMutex, `0x14` ReleaseMutex, `0x17` CreateEvent, `0x18` SignalEvent, `0x19` ClearEvent, `0x1F` MapMemoryBlock, `0x20` UnmapMemoryBlock, `0x21` CreateAddressArbiter, `0x22` ArbitrateAddress, `0x23` CloseHandle, `0x25` WaitSynchronizationN, `0x27` DuplicateHandle, `0x28` GetSystemTick, `0x2D` ConnectToPort, `0x32` SendSyncRequest, `0x35` GetProcessId, `0x38` GetResourceLimit, `0x3A` GetResourceLimitCurrentValues, `0x3C` Break, `0x3D` OutputDebugString. Also implement `0x02` QueryMemory, `0x15`/`0x16` semaphores, `0x1A`–`0x1E` timers and memory block, `0x24` WaitSynchronization1 (cheap given Task 2). Anything else → strict stop (exit 4, `UNIMPL SVC`).
  - `uint32_t fab::kern::va_to_pa(uint32_t va)` / `pa_to_va(uint32_t pa)`: linear heap VA 0x14000000 ↔ PA 0x20000000, VRAM VA 0x1F000000 ↔ PA 0x18000000; 0 on unmapped.
  - `void fab::kern::init_system_memory(const SysConfig&)` maps config memory 0x1FF80000 and shared page 0x1FF81000 (values per 3dbrew "Configuration Memory"; shared page date/time updated by the timer thread).
  - `0x08` CreateThread: new `KThread` via `Scheduler::spawn`; the body sets `ctx` (r0 arg, sp stack top, pc entry, tls page allocated per thread at 0x1FF82000 + 0x200 * index, fpscr 0x03C00000), arms a per-thread stop target, then calls `lookup_func(entry)` (or the interpreter fallback through `dispatch_jump`).
- MXCSR: `svc_dispatch` saves the host FP environment on entry and restores it on return (covers handoff to another thread inside a blocking SVC).

- [ ] **Step 1: Failing tests**: each SVC with hand-built `CPUContext` registers checks results (ControlMemory COMMIT heap at 0x08000000 then QueryMemory reports it; LINEAR commit returns an address in 0x14000000+ and `va_to_pa` maps it; CreateEvent→SignalEvent→WaitSynchronizationN returns index; GetSystemTick monotonic and within 5% of 268111856 Hz over 100 ms; unknown SVC 0x7F in strict mode stops with exit 4 and the exact `UNIMPL SVC 0x7F at 0x...` line (use the existing stop-hook test pattern from `game_shell_test.cpp`); Break logs and stops with exit 4 `GUEST BREAK reason=%u`; OutputDebugString text reaches the log sink.
- [ ] **Step 2: Run, expect FAIL.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run both presets, expect PASS.**
- [ ] **Step 5: Commit** `kernel: svc table, memory manager, config memory`.

### Task 4: IPC core and srv:

**Files:**
- Create: `src/hle/ipc.hpp`, `src/hle/ipc.cpp`, `src/hle/service.hpp`, `src/hle/service.cpp`, `src/hle/srv.cpp`
- Modify: `CMakeLists.txt` (new static lib `fabstyle_hle` from `src/hle/*.cpp`, linked by `fabstyle_game`, added to `FAB_SDK_LIBS`; test file `tests/cpp/hle_ipc_test.cpp` in a new `hle_tests` executable registered with `add_test`)
- Test: `tests/cpp/hle_ipc_test.cpp`

**Interfaces:**
- Consumes: Tasks 2–3 (`KObject`, `HandleTable`, `svc_dispatch` for 0x2D and 0x32).
- Produces:
  - `struct IpcRequest { uint32_t header, cmd_id; std::vector<uint32_t> normal; /* translate params decoded */ std::vector<uint32_t> handles; struct Buf { uint32_t addr, size; int kind; } ; std::vector<Buf> buffers; uint32_t caller_pc; }` and `class IpcResponse` builder that writes `(cmd_id<<16)|(n<<6)|t`, result word, values, translated handles (copy/move descriptors) and static buffer descriptors back to TLS+0x80.
  - `class Service : public KObject { public: explicit Service(std::string name); virtual void handle(const IpcRequest&, IpcResponse&) = 0; const std::string& name() const; };` plus `void register_service(std::shared_ptr<Service>)` and `std::shared_ptr<Service> find_service(std::string_view)`.
  - Unknown command: strict → stop `UNIMPL IPC <name> cmd 0x%08X at 0x%08X` exit 4; tolerant → log same line, respond header `(cmd_id<<16)|(1<<6)` with result `0xD900182F`.
  - `void fab::hle::set_strict(bool)`; `--trace-svc` logs `IPC <service> 0x<header> -> 0x<result>`.
  - `srv:`: RegisterClient `0x00010002`, EnableNotification `0x00020000` (returns a semaphore handle), GetServiceHandle `0x00050100` (8-byte name + length + flags; unknown name → result `0xD8E06406`), Subscribe `0x00090040`/ReceiveNotification `0x000B0000` if traced.

- [ ] **Step 1: Failing tests**: header encode/decode round-trip; translate descriptors (copy handle `0x0`, move handle `0x10`, calling PID `0x20`, static buffer `(size<<14)|(id<<10)|2`, mapped buffer `(size<<4)|0x8|perm<<1`) parsed; `ConnectToPort("srv:")` then GetServiceHandle of a test service returns a handle whose SendSyncRequest reaches the service; unknown service name error; unknown command strict/tolerant behaviour with exact lines.
- [ ] **Step 2–4: Run FAIL → implement → PASS on both presets.**
- [ ] **Step 5: Commit** `hle: IPC core, service registry and srv:`.

### Task 5: fs:USER and archives

**Files:**
- Create: `src/hle/fs_archive.hpp`, `src/hle/fs_archive.cpp` (host backends), `src/hle/fs_user.cpp` (IPC)
- Test: `tests/cpp/hle_fs_test.cpp`

**Interfaces:**
- Consumes: Task 4 `Service`, IPC types; `fab::DataDirs` from `src/platform/paths.hpp`; `fab::path_from_utf8/path_to_utf8`.
- Produces:
  - `struct FsRoots { std::filesystem::path romfs, romfs_overlay /* empty for jp */, savedata, extdata; };` and `void fab::hle::install_fs(const FsRoots&)`.
  - `std::optional<std::filesystem::path> fab::hle::safe_join(const std::filesystem::path& root, std::u16string_view guest_path)` — `nullopt` for `..`, empty components, `:`, `\\`, absolute host forms.
  - Archives: RomFS / SelfNCCH (id `0x3`, and `0x2345678A` if the game uses it), SaveData (`0x4`), ExtSaveData (`0x6`), SDMC (`0x9`) → "not available" result `0xC8804478`.
  - fs:USER commands (expected IDs): Initialize `0x08010002`, OpenFile `0x080201C2`, OpenFileDirectly `0x08030204`, DeleteFile `0x08040142`, RenameFile `0x08050244`, DeleteDirectory `0x08060142`, CreateFile `0x08080202`, CreateDirectory `0x08090182`, OpenDirectory `0x080B0102`, OpenArchive `0x080C00C2`, CloseArchive `0x080E0080`, FormatSaveData `0x084C0242`, CreateExtSaveData `0x08510242`, InitializeWithSdkVersion `0x08610042`, plus others the trace shows. File session: Read `0x080200C2`, Write `0x08030102`, GetSize `0x08040000`, SetSize `0x08050080`, Close `0x08080000`, Flush `0x08090000`. Directory session: Read `0x08010042`, Close `0x08020000`.
  - First run: SaveData/ExtSaveData open on a missing folder → the "not formatted / not found" result from 3dbrew (expected `0xC8A04554` for SaveData, `0xC8A04478` for ExtSaveData) so the game formats it.
  - RomFS reads come from the overlay file when it exists, else the base file; RomFS is read-only.

- [ ] **Step 1: Failing tests**: `fs path escape rejected` (Review Focus 2: `..`, `/../x`, `C:x`, `\\x`, `a//b`); `archives under non-ascii root` (Review Focus 3: roots under a temp dir named `Prova Città`); overlay wins over base; base used when overlay missing; jp has no overlay; read at offset/size; SaveData unformatted → format → create/write/read/rename/delete; ExtSaveData create → open; directory listing entries in 3dbrew `FS_DirectoryEntry` layout (UTF-16 name, short name, attributes, size).
- [ ] **Step 2–4: FAIL → implement → PASS both presets.**
- [ ] **Step 5: Commit** `hle: fs:USER with RomFS overlay and host saves`.

### Task 6: APT:U, cfg:u, ndm:u and stubs

**Files:**
- Create: `src/hle/apt.cpp`, `src/hle/cfg.cpp`, `src/hle/stubs.cpp` (ndm:u, dsp::DSP, y2r:u, gsp::Lcd, err:f, hid:SPVR alias of hid:USER registered in Task 7)
- Test: `tests/cpp/hle_misc_test.cpp`

**Interfaces:**
- Consumes: Task 4.
- Produces:
  - APT:U: GetLockHandle `0x00010040` (mutex handle), Initialize `0x00020080` (two events: notification, resume; resume signalled at start), Enable `0x00030040`, InquireNotification `0x000B0040` (none), ReceiveParameter `0x000D0080` / GlanceParameter `0x000E0080` (first call returns the wakeup parameter: sender = home menu applet id `0x101`, command Wakeup `1`; later → result "no parameter"), NotifyToWait `0x00430040`, GetSharedFont `0x00440000` (result "not available" until M3 decides fonts), AppletUtility `0x004B00C2`, SetAppCpuTimeLimit `0x004F0080`, GetAppCpuTimeLimit `0x00500040`; others by trace.
  - cfg:u: GetConfigInfoBlk2 `0x00010082` (blocks: `0x000A0002` language = 0 Japanese, `0x000B0000` country, `0x000A0000` username from `config.ini` `[system] username` default `FabStyle` as UTF-16, `0x00070001` sound mode, `0x00050005` stereo camera, `0x000F0004` model, others zero-filled with the size the game asks), SecureInfoGetRegion `0x00020000` (0 = JPN), GetRegionCanadaUSA `0x00040000`, GetSystemModel `0x00050000`.
  - dsp::DSP stub: RegisterInterruptEvents `0x00150082`, GetSemaphoreEventHandle `0x00160000` (event handle), SetSemaphoreMask `0x00170040`, LoadComponent `0x001100C2` (success, "loaded" = true, firmware not run), UnloadComponent `0x00120000`, FlushDataCache `0x00130082`, InvalidateDataCache `0x00140082`, GetHeadphoneStatus `0x001F0000`, ConvertProcessAddressFromDspDram `0x000C0040`, WriteProcessPipe `0x000D0082`, ReadPipeIfPossible `0x001000C0` (0 bytes), RecvData/RecvDataIsReady `0x00010040`/`0x00020040`.
  - ndm:u, y2r:u, gsp::Lcd, err:f: only commands the trace shows, success or documented "not available".

- [ ] **Step 1: Failing tests** per command listed (command buffer in, expected response out), including the first/second ReceiveParameter difference and the username UTF-16 from a test config.
- [ ] **Step 2–4: FAIL → implement → PASS both presets.**
- [ ] **Step 5: Commit** `hle: APT, cfg, dsp and stub services`.

### Task 7: hid:USER shared memory

**Files:**
- Create: `src/hle/hid.cpp`, `src/hle/hid.hpp`
- Modify: `src/game/input.hpp/.cpp` only to expose a thread-safe snapshot `fab::PadSnapshot fab::input_snapshot()` (buttons bitmask in 3DS layout, circle pad x/y in -0x9C..0x9C)
- Test: `tests/cpp/hle_hid_test.cpp`

**Interfaces:**
- Consumes: Task 4; `KSharedMemory`; existing input state.
- Produces: GetIPCHandles `0x000A0000` (shared memory handle + 5 events: PAD0, PAD1, Accel, Gyro, DebugPad), EnableAccelerometer `0x00110000`, DisableAccelerometer `0x00120000`, EnableGyroscopeLow `0x00130000`, DisableGyroscopeLow `0x00140000`, GetGyroscopeLowRawToDpsCoefficient `0x00150000`, GetGyroscopeLowCalibrateParam `0x00160000`, GetSoundVolume `0x00170000`. Shared memory layout per 3dbrew "HID Shared Memory" (pad section: ticks, index, current state, 8 ring entries; touch section; accel/gyro zero). `void fab::hle::hid_update(uint64_t tick)` called from the timer thread every 4 ms (≈234 Hz) writes the next entry and signals PAD0.
- `hid:SPVR` registered as the same service object.

- [ ] **Step 1: Failing tests**: after GetIPCHandles and two updates with a pressed A button, the ring index advanced, entry has A set in current and in "pressed" bits, PAD0 event signalled; circle pad values written; touch zero.
- [ ] **Step 2–4: FAIL → implement → PASS both presets.**
- [ ] **Step 5: Commit** `hle: hid:USER shared memory fed by host input`.

### Task 8: gsp::Gpu minimal, VBlank and game wiring

**Files:**
- Create: `src/hle/gsp.cpp`, `src/hle/gsp.hpp`, `src/hle/frame_counter.hpp`, `src/hle/frame_counter.cpp`
- Modify: `src/game/main.cpp` (options `--frames N`, `--trace-svc`, `--strict`/`--tolerant`; install services; thread-local `current_ctx` via `fab_current_ctx`; main thread adopted as `KThread` id 1 priority 0x30 from exheader; stack size from exheader; `title_id` passed to fs), `src/game/guest.cpp/.hpp` (stop from any guest thread ends the run: status set once, runner waits on a "stopped" condition instead of `join` on the main guest thread), `src/runtime/loader.cpp` (stack size from `ExHeaderInfo::stack_size`, not hard-coded), `tools/fabstyle_tools/extract.py` (write `title_id` into `exheader.json`)
- Test: `tests/cpp/hle_gsp_test.cpp`, `tests/cpp/game_shell_test.cpp` (extend), `tests/tools/test_game_headless.py` (extend)

**Interfaces:**
- Consumes: Tasks 1–7.
- Produces:
  - gsp::Gpu: WriteHWRegs `0x00010082`, WriteHWRegsWithMask `0x00020084`, ReadHWRegs `0x00040080` (stored values; zero default), SetBufferSwap `0x00050200`, FlushDataCache `0x00080082`, InvalidateDataCache `0x00090082`, SetLcdForceBlack `0x000B0040`, TriggerCmdReqQueue `0x000C0000`, SetAxiConfigQoSMode `0x00100040`, RegisterInterruptRelayQueue `0x00130042` (returns thread index + shared memory handle; first registrant gets result `0x2A07519E` "first initialization" per 3dbrew), UnregisterInterruptRelayQueue `0x00140000`, AcquireRight `0x00160042`, ReleaseRight `0x00170000`, StoreDataCache `0x001F0082`.
  - Shared memory 0x1000: interrupt queue per client at `index*0x40` (byte0 offset, byte1 count, byte2 error, byte3 flags, IDs from +0xC, max 0x34), GX command queue at `0x800 + index*0x200`. Interrupt IDs: PSC0 0, PSC1 1, VBlank0 2, VBlank1 3, PPF 4, P3D 5, DMA 6.
  - TriggerCmdReqQueue consumes all queued GX commands; completion interrupts: RequestDma → DMA, ProcessCommandList → P3D, MemoryFill → PSC0/PSC1 per filled buffer, DisplayTransfer and TextureCopy → PPF, FlushCacheRegions → none. No drawing. MemoryFill still fills guest memory with the value (cheap and keeps CPU-visible state right).
  - VBlank timer at 59.83 Hz: pushes VBlank0 and VBlank1 to every registered client and signals its event.
  - `FrameCounter`: counts wakeups of a WaitSynchronization1/N whose handles include the GSP interrupt event and that the VBlank woke, per thread; consecutive count resets if another thread becomes the counter or an `UNIMPL` occurs. When `--frames N` is reached headless: print `M2: frame loop reached (N vblank waits) thread=<id> pc=0x%08X`, stop with exit 0.
- Exit/halt from any guest thread ends the process with the right code (Review Focus 1).

- [ ] **Step 1: Failing tests**: RegisterInterruptRelayQueue + VBlank tick writes IDs 2 and 3 into the queue and signals the event; TriggerCmdReqQueue MemoryFill fills memory and queues PSC0; frame counter reaches N only with consecutive same-thread waits; `test_secondary_thread_halt_ends_process` (a test executable/guest helper where a spawned thread halts while main waits forever → runner reports Halted/exit code, no hang, 10 s timeout); `pause with secondary threads` (Review Focus 5: pause/resume while two threads ping-pong events, no deadlock, counter continues); `title_id` present in `exheader.json` from a synthetic extract; stack size from exheader used by the loader.
- [ ] **Step 2–4: FAIL → implement → PASS both presets.** Run full `pytest -q tests/tools` too.
- [ ] **Step 5: Commit** `hle: gsp::Gpu minimal, VBlank timer, frame counter; game wiring`.

### Task 9: Boot the real game (game-driven loop)

**Files:**
- Modify: whichever `src/runtime/kernel/*` and `src/hle/*` files the trace requires; `tests/tools/test_boot.py`; `docs/superpowers/notes/m2-boot-trace.md` (new, committed: ordered list of SVC/IPC commands the game uses with the result returned, no game data)
- Test: `tests/tools/test_boot.py`

**Interfaces:**
- Consumes everything above.

- [ ] **Step 1: Update the failing test**: `test_boot.py` runs `FabStyleGame_jp.exe --headless --strict --frames 120 --assets original_assets` and, when `build/win-clang/FabStyleGame_en.exe` and the extracted patch exist, the `en` exe with `--data` pointing to a temp data dir whose `mods/0004000000071D00/romfs` is the local patch romfs (copy or junction from `patch/`), expecting exit 0 and the line `^M2: frame loop reached \(120 vblank waits\) thread=\d+ pc=0x[0-9A-F]{8}$`. Timeout 300 s. Skip when the dump is missing.
- [ ] **Step 2: Run with `--trace-svc`**, read the first `UNIMPL` (or hang: use the trace's last lines) and implement exactly that command per 3dbrew, with a unit test in the owning service's test file. Repeat. Each fix is its own commit `hle: <service> <command>` or `kernel: <svc>`.
- [ ] **Step 3: Record** each command added in `docs/superpowers/notes/m2-boot-trace.md`.
- [ ] **Step 4: Run** `test_boot.py` for jp and en, the full `ctest` on both presets and `pytest -q`; expect PASS.
- [ ] **Step 5: Commit** `m2: game boots to the frame loop (jp, en)`.
- Stop rule: if 5 consecutive fixes do not move the first `UNIMPL`/hang point, or a hang cannot be attributed to a missing command, stop and report the trace tail and the hypothesis instead of guessing (this goes to the controller as BLOCKED).
