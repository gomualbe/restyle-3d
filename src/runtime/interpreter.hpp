#pragma once
#include <cstdint>
#include "fabstyle/cpu_context.h"

namespace fab {

// Interprets ARM code from `pc`. Returns when the next PC == stop_pc AND ctx->r[13] equals the
// SP value at entry (AAPCS callees restore SP, so inner recursive returns to the same address
// do not stop early).
//
// ctx->r[15] convention: before each instruction it is set to (instruction address + 8), i.e.
// the architectural PC value; after a PC-writing instruction it holds the branch target.
//
// Calls (BL/BLX): LR = address+4; a native target (lookup_func) is called and execution
// continues at the saved return address; otherwise interpretation continues at the target.
// Non-call transfers to a native function (tail calls): `ret = r14; fn(ctx); next = ret`.
// Thumb targets call fab_fatal_thumb.
void interp_run(CPUContext* ctx, uint32_t pc, uint32_t stop_pc);

// As interp_run, but the stop test also requires ctx->r[13] == stop_sp (the SP at the
// function entry the caller wants to return to).
void interp_run_until(CPUContext* ctx, uint32_t pc, uint32_t stop_pc, uint32_t stop_sp);

}  // namespace fab
