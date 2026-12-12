# M2 boot trace (jp, `--headless --strict --frames 120`)

Ordered by first use. Count is over the whole 120-frame run. Result is the value the HLE/kernel returned
(IPC rows: result code of the reply; SVC rows: r0). No game data is recorded here.

| # | Kind | Call | Count | Result |
|---|------|------|-------|--------|
| 1 | SVC | 0x21 CreateAddressArbiter | 1 | 0x00000000 |
| 2 | SVC | 0x38 GetResourceLimit | 1 | 0x00000000 |
| 3 | SVC | 0x3A GetResourceLimitCurrentValues | 1 | 0x00000000 |
| 4 | SVC | 0x23 CloseHandle | 12 | 0x00000000 |
| 5 | SVC | 0x01 ControlMemory | 2 | 0x00000000 |
| 6 | SVC | 0x27 DuplicateHandle | 1 | 0x00000000 |
| 7 | SVC | 0x2D ConnectToPort | 1 | 0x00000000 |
| 8 | IPC | srv: 0x00010002 | 1 | 0x00000000 |
| 9 | IPC | srv: 0x00020000 | 1 | 0x00000000 |
| 10 | SVC | 0x08 CreateThread | 3 | 0x00000000 |
| 11 | IPC | srv: 0x00050100 | 14 | 0x00000000 |
| 12 | IPC | APT:U 0x00010040 | 1 | 0x00000000 |
| 13 | SVC | 0x25 WaitSynchronizationN | 128 | 0x00000000 |
| 14 | IPC | APT:U 0x00020080 | 1 | 0x00000000 |
| 15 | SVC | 0x17 CreateEvent | 5 | 0x00000000 |
| 16 | SVC | 0x14 ReleaseMutex | 7 | 0x00000000 |
| 17 | IPC | ndm:u 0x00140040 | 1 | 0x00000000 |
| 18 | IPC | ndm:u 0x00060040 | 1 | 0x00000000 |
| 19 | SVC | 0x22 ArbitrateAddress | 7 | 0x00000000 |
| 20 | IPC | APT:U 0x00030040 | 1 | 0x00000000 |
| 21 | IPC | APT:U 0x00430040 | 1 | 0x00000000 |
| 22 | SVC | 0x19 ClearEvent | 120 | 0x00000000 |
| 23 | IPC | APT:U 0x000E0080 | 1 | 0x00000000 |
| 24 | IPC | APT:U 0x000D0080 | 1 | 0x00000000 |
| 25 | IPC | APT:U 0x004B00C2 | 2 | 0x00000000 |
| 26 | IPC | fs:USER 0x08010002 | 1 | 0x00000000 |
| 27 | IPC | hid:USER 0x000A0000 | 1 | 0x00000000 |
| 28 | SVC | 0x1F MapMemoryBlock | 2 | 0x00000000 |
| 29 | IPC | fs:USER 0x08030204 | 2 | 0x00000000 |
| 30 | IPC | fs:file 0x080200C2 | 153 | 0x00000000 |
| 31 | IPC | fs:file 0x08080000 | 1 | 0x00000000 |
| 32 | IPC | gsp::Gpu 0x00160042 | 1 | 0x00000000 |
| 33 | IPC | gsp::Gpu 0x00130042 | 1 | 0x2A07519E |
| 34 | IPC | gsp::Gpu 0x000C0000 | 4 | 0x00000000 |
| 35 | IPC | gsp::Gpu 0x000B0040 | 1 | 0x00000000 |
| 36 | IPC | cfg:u 0x00010082 | 1 | 0x00000000 |
| 37 | IPC | gsp::Gpu 0x00080082 | 3 | 0x00000000 |
| 38 | IPC | dsp::DSP 0x001100C2 | 1 | 0x00000000 |
| 39 | IPC | dsp::DSP 0x00150082 | 1 | 0x00000000 |
| 40 | IPC | dsp::DSP 0x00160000 | 1 | 0x00000000 |
| 41 | IPC | dsp::DSP 0x00170040 | 1 | 0x00000000 |
| 42 | IPC | dsp::DSP 0x000D0082 | 1 | 0x00000000 |
| 43 | IPC | dsp::DSP 0x00070040 | 1 | 0x00000000 |

## What each boot fix was

Each row is a first stop point of the headless exe, the cause and the change (3dbrew conventions only).

| Stop before | Cause | Change |
|-------------|-------|--------|
| `UNIMPL IPC ndm:u cmd 0x00140040` | ndm OverrideDefaultDaemons | ndm:u 0x0014/0x0015 (OverrideDefaultDaemons/ResetDefaultDaemons) and 0x0006/0x0007 (SuspendDaemons/ResumeDaemons): success; no network daemons are emulated, so there is nothing to suspend or resume. |
| `UNIMPL IPC ndm:u cmd 0x00060040` | ndm SuspendDaemons | as above |
| hang in a `svc 0x22` with garbage registers | recompiler emitted a merged shared tail (lower address) before the function entry, so the function started in the tail | `tools/fabstyle_tools/recomp/emit.py`: when the entry is not the lowest address, start with `goto L_<entry>` |
| `GUEST FAULT addr=0x1FF81084` | config memory and shared page never mapped in the game | `init_system_memory` is called at boot |
| `UNIMPL IPC err:f cmd 0x00010800` | the guest threw a fatal error (a file open failed) | err:f ThrowFatalError decodes FatalErrInfo and stops the guest with it |
| fatal error from a failed `rom:/shaders/...` open | the RomFS file hash chains used the wrong parent offset table, the guest's hash lookup missed files | `romfs_builder.cpp`: file chains hash with the parent directory offset; the cache fingerprint carries a builder version so old images rebuild |
| `UNIMPL IPC dsp::DSP cmd 0x00070040` | dsp SetSemaphore | success: the DSP firmware is not run, so nothing is signalled |

The frame loop line is then printed by the game exe: `M2: frame loop reached (120 vblank waits) thread=3 pc=0x001DC150`.

## Main-thread liveness during the 120 frames (final review I6)

Captured with `--headless --strict --frames 120 --trace-svc` (SVC trace lines now start with `[t<id>]`, the kernel
thread id; the IPC line of a request is printed just before the `SendSyncRequest` line of the same thread).
jp and en give the same counts.

| Thread | SVC trace lines | Notes |
|--------|-----------------|-------|
| 1 (main) | 243 | all during boot; none after the last DSP init request |
| 2 | 8 | boot only |
| 3 | 241 | `WaitSynchronizationN` / `ClearEvent` pairs on the GSP interrupt event: the 120 counted frames |

Last calls of thread 1 (everything after them, ~230 trace lines, is thread 3):

```
IPC dsp::DSP 0x001100C2      LoadComponent
[t1] SVC 0x17 CreateEvent    -> handle 0x27
IPC dsp::DSP 0x00150082      RegisterInterruptEvents (the event above)
IPC dsp::DSP 0x00160000      GetSemaphoreEventHandle
IPC dsp::DSP 0x00170040      SetSemaphoreMask
IPC dsp::DSP 0x000D0082      WriteProcessPipe
IPC dsp::DSP 0x00070040      SetSemaphore
[t1] SVC 0x25 WaitSynchronizationN  handles=[0x27 (KEvent)] timeout=infinite   (entered, never returns)
```

Result: **thread 1 is not active during the counted frames.** It is blocked forever in `WaitSynchronizationN` on the
event it registered with `dsp::DSP` RegisterInterruptEvents; the DSP HLE never signals it (the DSP firmware is not
run). The counted `thread=3` waits are the SDK's GSP interrupt-relay thread, which wakes on every VBlank whatever
thread 1 does. The M2 criterion is met literally (thread=3 for 120 consecutive waits) but does not show that the
main loop runs. (The `[tN] ... SVC` line is printed when the SVC returns, so a blocked wait leaves no line; the
blocked wait above was seen with a temporary local `ENTER` print that is not part of the tree.) Next step belongs to
M3/M4: signal the DSP interrupt events so thread 1 proceeds.
