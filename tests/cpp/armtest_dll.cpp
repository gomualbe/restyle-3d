// Test-only shared library: runs ONE instruction through arm_exec_normal for the differential
// oracle (tests/tools/test_arm_oracle.py). Never part of the shipped runtime.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <xmmintrin.h>
#include "fabstyle/arm_exec.h"
#include "runtime/memory.hpp"

// The Python test mirrors this layout with ctypes; keep both in sync.
static_assert(sizeof(CPUContext) == 240, "CPUContext size");
static_assert(offsetof(CPUContext, r) == 0, "r");
static_assert(offsetof(CPUContext, n) == 64, "n");
static_assert(offsetof(CPUContext, q) == 80, "q");
static_assert(offsetof(CPUContext, ge) == 84, "ge");
static_assert(offsetof(CPUContext, thumb) == 88, "thumb");
static_assert(offsetof(CPUContext, fpscr) == 92, "fpscr");
static_assert(offsetof(CPUContext, vfp) == 96, "vfp");
static_assert(offsetof(CPUContext, excl_addr) == 224, "excl_addr");
static_assert(offsetof(CPUContext, excl_valid) == 228, "excl_valid");
static_assert(offsetof(CPUContext, tls) == 232, "tls");

static const uint32_t kScratchSize = 0x3000;
static const uint32_t kInsnPc = 0x10008;   // instruction at 0x10000, R15 reads as +8
static int g_unimpl = 0;

// Replaces the runtime's exiting version: records the event so the oracle can report it.
extern "C" void fab_unimplemented(uint32_t) { g_unimpl = 1; }

extern "C" {

__declspec(dllexport) uint32_t at_scratch_size(void) { return kScratchSize; }
__declspec(dllexport) uint32_t at_ctx_size(void) { return (uint32_t)sizeof(CPUContext); }
__declspec(dllexport) int at_last_unimplemented(void) { return g_unimpl; }
// ArmInsnClass value of a word (the decode shared with arm_exec_normal)
__declspec(dllexport) int at_class_of(uint32_t insn) { return (int)arm_class_of(insn); }

__declspec(dllexport) void at_step(CPUContext* c, uint32_t insn, uint8_t* scratch, uint32_t scratch_addr)
{
    static bool inited = false;
    static uint32_t mapped_at = 0;
    if (!inited) {
        if (!fab::mem_init()) return;
        inited = true;
    }
    if (mapped_at != scratch_addr) {
        if (!fab::mem_map(scratch_addr, kScratchSize, true)) return;
        mapped_at = scratch_addr;
    }
    g_unimpl = 0;
    std::memcpy(MEM_PTR(scratch_addr), scratch, kScratchSize);
    {   // simulate guest thread entry: mirror FPSCR into the host MXCSR, restore afterwards
        unsigned saved_csr = _mm_getcsr();
        arm_fpenv_sync(c);
        if (arm_cond_pass(c, insn >> 28)) arm_exec_normal(c, insn, kInsnPc);
        _mm_setcsr(saved_csr);
    }
    std::memcpy(scratch, MEM_PTR(scratch_addr), kScratchSize);
}

}
