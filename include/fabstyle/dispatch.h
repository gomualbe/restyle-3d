#ifndef FABSTYLE_DISPATCH_H
#define FABSTYLE_DISPATCH_H
#include <stddef.h>
#include <stdint.h>
#include "fabstyle/cpu_context.h"
#include "fabstyle/arm_exec.h"   /* fab_unimplemented */

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*GuestFunc)(CPUContext*);
typedef struct { uint32_t addr; GuestFunc fn; } FuncEntry;

/* Sorted by addr; provided by generated code (tests provide their own). */
extern const FuncEntry g_func_table[];
extern const size_t g_func_count;
/* SHA-256 (lowercase hex) of the code image the tables were generated from; provided by generated code,
 * checked against the loaded code at boot. Only the game executable references it. */
extern const char g_code_sha256[];

GuestFunc lookup_func(uint32_t addr);                      /* binary search, NULL if absent */
/* Call semantics: runs target until it returns to ctx->r[14]. */
void dispatch_indirect(CPUContext* ctx, uint32_t target);
/* Computed jump (not a call) out of generated code: lr0/sp0 are the LR and SP captured at the
 * entry of the calling function. A registered target is called (tail call; it returns to the
 * current r14). Otherwise the target is interpreted until pc == lr0 with r13 == sp0. */
void dispatch_jump(CPUContext* ctx, uint32_t target, uint32_t lr0, uint32_t sp0);
/* Interpreter entry for thunked functions: runs from pc until pc == stop_pc. */
void interp_run_c(CPUContext* ctx, uint32_t pc, uint32_t stop_pc);
/* Provided by the kernel layer (src/runtime/kernel/svc.cpp); tests may provide a stub. pc = address of the SVC insn. */
void svc_dispatch(CPUContext* ctx, uint32_t imm, uint32_t pc);
/* Thumb target reached: prints "unimplemented: thumb at 0x%08X", exit code 4. */
void fab_fatal_thumb(uint32_t addr);

#ifdef __cplusplus
}
#endif
#endif
