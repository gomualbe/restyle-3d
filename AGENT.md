# Project: FabStyle (CTR-P-AFVJ) static recompilation to PC

Goal: port the Nintendo 3DS game FabStyle to Windows (later Linux/macOS) by static
recompilation of `original_assets/exefs/code.bin` to C, with a runtime written from scratch
(SDL2 + OpenGL 3.3+). Design: `docs/superpowers/specs/2026-12-10-fabstyle-pc-port-design.md`.
Current plan: `docs/superpowers/plans/2026-12-10-plan1-foundation-cpu.md`.

## Source CPU
- ARM11 MPCore is **ARMv6K**: ARM and Thumb-1/Thumb (16-bit + BL/BLX pair). **No Thumb-2.**
- VFPv2 for floating point. Host: x86_64.

## Memory model (CRITICAL)
- Guest pointers are always `uint32_t`. Never cast a guest address to a native pointer
  without going through the memory layer.
- Access guest memory only via `MEM_READ8/16/32`, `MEM_WRITE8/16/32`, `MEM_PTR(addr)`
  (`g_mem_base + (uint32_t)addr`).

## CPU architecture rulings
- `CPUContext` holds `uint32_t r[16]`, split NZCVQ and GE flags (no CPSR word), the Thumb flag,
  FPSCR and VFP state.
- All instruction semantics live in `include/fabstyle/arm_exec.h` (C11, `static inline`).
  Every helper has the uniform signature `(CPUContext* c, uint32_t insn, uint32_t pc)`.
  `arm_exec_normal(c, insn, pc)` decodes the instruction class and is used by BOTH the
  interpreter and the generated code.
- Helpers treat R15 as an ordinary destination (data-processing with Rd=15, `LDR pc`,
  `LDM` with pc in the list write `c->r[15]`). The caller treats `c->r[15]` as the branch target.
- Recompiled functions: `void func_<HEXADDR>(CPUContext* ctx);`.
- Indirect targets that cannot be resolved statically go to the ARM interpreter fallback
  (via the central dispatch table).

## HLE boundary
- Do not recompile the 3DS kernel or GPU/DSP drivers.
- HLE happens at the **IPC level** (`svc 0x32` SendSyncRequest and the services behind it),
  NOT by identifying `nn::` functions in the game code.
- Other `svc`s are handled by the runtime kernel (`src/runtime/`); services in `src/hle/`.

## Licensing (strict)
- Project license: MIT.
- **No GPL code, ever**: do not copy, adapt or consult Citra/Azahar (or any GPL) source.
- Dependencies must be permissive only: MIT / BSD / zlib / BSL (SDL2, Capstone, glad, Teakra, doctest).
- `unicorn` (pip, GPLv2) is allowed ONLY as an optional test oracle in dev extras; it is never
  linked, shipped or vendored.
- Never commit the ROM, anything under `original_assets/`, `patch/`, `mods/`, or generated
  code (generated output lives in `build/` only).
- Never modify anything inside `original_assets/`.

## Tooling
- Python runs in the project venv `.venv` (gitignored) with `fabstyle_tools` installed
  editable: `py -3.10 -m venv .venv`, `.venv\Scripts\python -m pip install -e .[dev]`.
  Every command: `.venv\Scripts\python -I ...` (e.g. `-I -m pytest -q`).
- C/C++ build: CMake + Ninja + clang-cl. `scripts\build.cmd` (locates VS via vswhere, loads
  vcvars64) then `ctest --preset win-clang`. C++ tests use doctest (`tests/cpp`).
- Coding: generated code is C11; the runtime (src/runtime, src/hle, src/platform) is C++17.
  Generated C is split into chunks (max ~500 functions per file).

## Layout
    AGENT.md  CMakeLists.txt  CMakePresets.json  pyproject.toml  LICENSE  README.md
    cmake/          toolchain and dependency helpers
    docs/           design, plans, reverse-engineering notes
    include/        shared headers (fabstyle/*.h: mem, cpu_context, dispatch, arm_exec)
    scripts/        build.cmd
    tools/fabstyle_tools/  the installable Python package: extract.py (ROM extractor),
                           variants.py + ips.py (jp/en code images), recomp/ (recompiler, Capstone)
    src/runtime/    memory, context, dispatch, ARM interpreter, kernel, threads
    src/hle/        services (srv, apt, fs, hid, gsp, dsp, y2r, cfg, stubs)
    src/gpu/        PICA200 -> OpenGL
    src/audio/      DSP HLE and mixer
    src/platform/   SDL, config, main
    tests/          cpp (doctest) and tools (pytest)
    original_assets/ (user-generated, git-ignored)   build/ (generated, ignored)
    mods/, patch/   (user-local, ignored)            third_party/ (permissive deps)
