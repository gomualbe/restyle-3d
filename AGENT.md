\# Project: FabStyle (CTR-P-AFVJ) Static Recompilation



\## Objective

Port the Nintendo 3DS executable (`original\_assets/exefs/code.bin`) to native 64-bit C/C++ targeting PC (Windows/Linux/macOS) using SDL2 and OpenGL 3.3+.



\## Target Architecture \& Memory Model (CRITICAL)

\- \*\*Source CPU\*\*: ARMv6K / Thumb-2 (32-bit little-endian).

\- \*\*Host CPU\*\*: x86\_64 / ARM64 (64-bit).

\- \*\*32-bit Virtual Address Space\*\*: All game pointers MUST remain 32-bit (`uint32\_t`). NEVER cast a 32-bit game address directly to a native 64-bit `void\*` without adding the global `g\_mem\_base` offset.

\- \*\*Memory Access Macros\*\*: Always read/write emulated memory using these macros:

&#x20; - `MEM\_READ8(addr)`, `MEM\_READ16(addr)`, `MEM\_READ32(addr)`

&#x20; - `MEM\_WRITE8(addr, val)`, `MEM\_WRITE16(addr, val)`, `MEM\_WRITE32(addr, val)`

&#x20; - `MEM\_PTR(addr)` -> returns `(uint8\_t\*)(g\_mem\_base + (uint32\_t)(addr))`



\## CPU State \& Calling Convention

\- Maintain a `CPUContext` struct containing `uint32\_t r\[16]`, `uint32\_t cpsr`, and VFP/NEON registers (`float s\[32]`, `double d\[16]`).

\- Every recompiled function must follow the signature: `void func\_<HEX\_ADDR>(CPUContext\* ctx);` (e.g., `void func\_00100000(CPUContext\* ctx);`).

\- Indirect branches (`bx`, `blx`, function pointers) must resolve through a central lookup table: `dispatch\_indirect(CPUContext\* ctx, uint32\_t target\_addr)`.



\## HLE (High-Level Emulation) Boundaries

\- Do NOT recompile Nintendo 3DS OS kernel or low-level GPU drivers.

\- Intercept system calls (`svc`) and route them to `src/runtime/svc.c`.

\- Identify and stub/implement `nn::fs`, `nn::hid`, `nn::gx`, `nn::ndsp`, and `nn::os` functions in `src/hle/` backed by SDL2 and OpenGL.



\## Coding Standards

\- Language: C11 for recompiled code (faster compile times), C++17 for HLE/Runtime layers.

\- Keep functions modular. Split generated C files into chunks of max 500 functions per file to prevent compiler memory exhaustion.

\- Never modify anything inside `original\_assets/`.



