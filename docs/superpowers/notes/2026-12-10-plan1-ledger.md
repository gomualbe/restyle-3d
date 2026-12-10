# SDD ledger — plan: docs/superpowers/plans/2026-12-10-plan1-foundation-cpu.md

Spec: docs/superpowers/specs/2026-12-10-fabstyle-pc-port-design.md
Branch: plan1-foundation (in main checkout, not a worktree)
Base of plan execution: see `git log` — first commit after "Plan 1: add decrypted CIA support"

## Setup rulings
Ruling: execute on branch `plan1-foundation` in the main checkout, not a git worktree — ROM, patch, original_assets and mods are gitignored files that exist only in the main checkout and integration tests need them — cost if wrong: none (branch isolates commits).
Ruling: implementers draft code through the local LM Studio model (houtini-lm MCP, qwen4-35b-a3b) where practical, at user's request; they must review and test every LM output — cost if wrong: slower turns.
Setup: patch copied to mods/0004000000071D00 (gitignored) so Task 3 `en` variant finds code.ips.

## Pre-flight scan
| Tasks | Shared file/interface | Finding | Ruling |
|---|---|---|---|
| T1↔T4,T6,T9,T10 | CMakeLists.txt | sequential edits, no conflict | — |
| T1↔T4 | tests/cpp/test_main.cpp | T4 `--fault-probe` needs custom doctest main; file not in T4 Files | R1 |
| T2↔T3 | original_assets/exefs/code.bin, conftest | T3 needs a mods fixture not defined anywhere | R2 |
| T3↔T8,T10 | build_variant(name, assets, mods) | consistent | — |
| T4↔T5,T6,T7 | CPUContext fields | consistent (n,z,c,v,q,ge,thumb,fpscr,vfp,excl_*,tls) | — |
| T5↔T6↔T9 | arm_exec_* signatures | T5/T6 mix 2-arg and 3-arg helpers; T9 emits uniform `arm_exec_<class>(ctx, word, pc)` | R3 |
| T5,T6↔T7,T8,T9 | instruction class decode | C++ interpreter and Python emitter would each need to pick the helper class -> two decoders that can diverge | R4 |
| T5↔T7,T9 | Rd=15 / LDR pc / LDM pc | T5 says "handled by caller" but gives the caller no way to compute the target | R5 |
| T6↔T7 | fab_unimplemented | used in T6, declared only in T7 dispatch.h | R6 |
| T6 | test_arm_oracle.py, fabstyle_armtest target | created by Step 4 but missing from T6 Files | R7 |
| T7↔T10 | svc_dispatch | T10 svc_trap.cpp in src/runtime would be globbed into fabstyle_runtime and clash with T7 test stub | R8 |
| T7↔T9 | interp_run(ctx, pc, stop_pc) | consistent | — |
| T8↔T9 | Insn.kind, Function | consistent; cond 0xF space not covered | R9 |
| T1..T10 self | tests vs code | T5 str_pre_wb has no exact values (acceptable, implementer picks); others self-consistent | — |

R1: T4 may modify tests/cpp/test_main.cpp to add the `--fault-probe` mode — needed by its own test — cost: none.
R2: T3 adds fixture `mods_path` to tests/tools/conftest.py (repo `mods/`, skip if `mods/0004000000071D00/exefs/code.ips` absent) — cost: none.
R3: every arm_exec_* helper has the uniform signature `(CPUContext* c, uint32_t insn, uint32_t pc)`; helpers that do not read PC ignore `pc` — simplest emitter — cost: none.
R4: T6 adds `static inline void arm_exec_normal(CPUContext* c, uint32_t insn, uint32_t pc)` to arm_exec.h that decodes the class and calls the right helper; T7 interpreter and T9 emitter both use it for every non-branch/non-svc instruction (emitter emits `arm_exec_normal(ctx, 0xW, 0xPC)`; with a constant word clang folds the decode). Python classify only distinguishes control-flow kinds — single semantic decoder — cost if wrong: slower generated code if folding fails (measure in T10).
R5: helpers treat R15 as an ordinary destination: dataproc with Rd=15 (S=0), LDR to pc and LDM with pc write the new value into c->r[15] (with any writeback); the caller then reads c->r[15] as the branch target (bit0=1 means Thumb). Dataproc Rd=15 with S=1 -> fab_unimplemented. — cost: none.
R6: T6 declares `void fab_unimplemented(uint32_t insn);` in arm_exec.h and defines it in src/runtime/unimplemented.cpp (prints `unimplemented insn 0x%08X` to stderr, exits code 4); T7 dispatch.h includes arm_exec.h instead of redeclaring — cost: none.
R7: T6 Files += tests/tools/test_arm_oracle.py, tests/cpp/armtest_dll.cpp, CMake target fabstyle_armtest (SHARED) — cost: none.
R8: T10 puts svc_trap.cpp in src/platform/ (executable-only sources), never in fabstyle_runtime — cost: none.
R9: arm_cond_pass(c, 0xF) returns 1; arm_exec_normal handles the 0xF space: PLD = nop, CLREX; anything else there -> fab_unimplemented. classify: 0xFA/0xFB prefix = blx_imm. — cost: none.

## Task log
Task 1: dispatched implementer (sonnet), base e2f1e22
Task 1: implementer DONE f6a8c71; reviewer dispatched (sonnet), package review-e2f1e22..f6a8c71.diff
Task 1: controller verified ⚠️ items: pytest 1 passed, build ok, ctest 100% (1/1); src/recompiled removed.
Task 1: minor findings logged (PATH reliance in build.cmd, global CMAKE_POLICY_VERSION_MINIMUM, doctest include style, AGENT.md planned layout wording) — not fixed, polish.
Task 1: complete (commits e2f1e22..f6a8c71, review clean)
Task 2: dispatched implementer (sonnet), base f6a8c71
Task 2: implementer DONE_WITH_CONCERNS 64a34a7
Ruling: BLZ backref test uses flag 0x10 (3 literals then backref) instead of the plan's 0x80 — a backref cannot be the first item processed in backward decoding (nothing to copy yet); plan vector was a defect — cost if wrong: none, real-ROM SHA gate also covers BLZ.
Ruling: BLZ footer orig_bottom value not used beyond output sizing as implemented — real-ROM SHA-256 matches — cost: none.
Note: LM Studio qwen4-35b-a3b timed out (300 s, all reasoning) on a RomFS walker request; future dispatches tell implementers to keep LM requests very small (one function) — cost: slower LM use.
LM recipe (verified by controller): mcp__houtini-lm__chat with message starting "/no_think", system "Answer with code only. Do not think step by step.", temperature 0.1 -> correct small function in ~30 s (~9 tok/s). Use only for one small function per request.
Task 2: reviewer dispatched (sonnet), package review-f6a8c71..64a34a7.diff
Task 2: review -> Needs fixes (1 Important, plan-mandated: no code.bin SHA/length gate in extract())
Ruling: accept the Important finding — spec §5.1 requires the extractor to check the product code AND the expected code.bin SHA-256; the plan's test list missed it — cost: none.
Task 2: minor (deferred): extract.main() lets ValueError traceback instead of clean message + exit 1
Task 2: minor (deferred): truncated/corrupt inputs raise struct.error/KeyError instead of ValueError (ncsd.py:341,377; extract.py:243; romfs.py:405,422-433; no file-sibling cycle guard)
Task 2: minor (deferred): blz footer inc word unused to validate output length
Task 2: minor (deferred): no end-to-end extract() test; unused fixture params in test_extract_code_bin; no synthetic NCSD locate test
Task 2: minor (deferred): extraction not atomic/stale files not cleaned; exheader.json lacks product code/title id
Task 2: fix round 1 dispatched (resume implementer)
Task 2: fix round 1 implementer DONE 958f209; scoped re-review dispatched (haiku)
Task 2: fix round 1/5 (1 addressed, 0 open; commits 64a34a7..958f209)
Task 2: minor (deferred): test_extract_rejects_wrong_code_hash final assert has an always-true `"expected" in msg` branch; no test for the length-mismatch branch
Task 2: controller verified: full pytest suite passes
Task 2: complete (commits f6a8c71..958f209, review clean)
Task 3: dispatched implementer (sonnet), base 958f209
Task 3: implementer DONE a74cc92; reviewer dispatched (sonnet)
Task 3: review Approved, 0 Critical/Important. Controller verified: CODE_LENGTH/CODE_SHA256 exist in extract.py (Task 2 fix), pytest full suite passes.
Task 3: minor (deferred): EOF-offset 0x454F46 quirk uncommented (ips.py:151); build_variant name typed str not Literal; CLI writes code_jp.bin before en check, traceback on en failure; test_variant_unknown_name needlessly ROM-gated; no RLE boundary/zero-run tests
Task 3: complete (commits 958f209..a74cc92, review clean)
Task 4: dispatched implementer (sonnet), base a74cc92
Task 4: implementer DONE 98e82e2; reviewer dispatched (sonnet)
Task 4: review Approved, 0 Critical/Important. Controller verified: rebuild shows no compiler warnings (only doctest's CMake deprecation notice), ctest 100%.
Task 4: minor (deferred): mem_map silently clamps ranges past 4 GiB (memory.cpp:188); mem_unmap rounds outward; fault offset in guard region printed truncated; thin tests for unmap/is_mapped/rounding; subprocess wait unbounded; fault_install double registration; windows.h without NOMINMAX/WIN32_LEAN_AND_MEAN
Task 4: complete (commits a74cc92..98e82e2, review clean)
Ruling R6b (amends R6): Task 5 (not 6) declares `void fab_unimplemented(uint32_t insn);` in arm_exec.h and defines it in src/runtime/unimplemented.cpp (stderr `unimplemented insn 0x%08X`, exit code 4) — T5 already needs it for dataproc S=1 Rd=15 — cost: none.
Ruling R10: unaligned LDR/STR/LDRH/STRH/LDRSH are plain unaligned accesses (ARMv6 with CP15 U=1, as on 3DS), no ARMv5 rotation; LDM/STM/LDRD/STRD/SWP ignore address bits[1:0] (force word alignment for LDM/STM/SWP; LDRD/STRD use the address as is). — cost if wrong: subtle load bugs; the Task 6 unicorn oracle may disagree on unaligned cases, which then must be excluded from the oracle comparison, not "fixed".
Task 5: dispatched implementer (sonnet), base 98e82e2; reviewer will be opus (CPU semantics are high-risk)
Task 5: implementer DONE_WITH_CONCERNS dc9c39f
Ruling: accept implementer choices for ARMv6 UNPREDICTABLE cases — STM base-in-list stores original base; LDM writeback+base-in-list: loaded value wins; MRS reports user mode 0x10; MSR updates only NZCVQ+GE; SPSR/S-bit/empty list/Rn=15 LDM/STM -> fab_unimplemented; LDRT/STRT = ordinary post-indexed (user mode anyway) — game code is compiler output that never relies on these — cost if wrong: a fab_unimplemented abort that names the insn.
Task 5: reviewer dispatched (opus)
Task 5: review (opus) Approved, 0 Critical/Important. Controller verified ctest passes.
Task 5: minor (deferred -> folded into Task 6 dispatch): LDRD/STRD odd Rt reads/writes r[16] OOB (arm_exec.h:376,379) -> guard with fab_unimplemented
Task 5: minor (deferred): dead (void)pc at :249; unused <stdlib.h>; fab_unimplemented not noreturn; signed >> implementation-defined (comment); flag tests for ADC/SBC/RSB/RSC/CMN, UMLAL, ROR, extra-ldst addressing modes, LDM DA wb missing
Note for Task 7: interworking — after LDR/LDM into PC (not dataproc), caller must check bit0 of r[15] (Thumb switch); BX also.
Task 5: complete (commits 98e82e2..dc9c39f, review clean)
Task 6: dispatched implementer (sonnet), base dc9c39f; reviewer opus
Task 6: implementer DONE_WITH_CONCERNS 99cc4b4 (oracle: 0 discrepancies; dataproc/multiply/media 2000 each, VFP 1587, ldst 1911)
Ruling: keep PC+12 for R15 in register-shifted-register operands and exclude that case from the unicorn oracle — UNPREDICTABLE in ARMv6, compilers never emit it; ARM ARM documents +12 — cost if wrong: none for compiled code.
Ruling: accept not-implemented set (VFP short vectors, D16-D31, FLDMX/FSTMX, f64 fixed-point VCVT -> fab_unimplemented; FPSCR cumulative flags never set) — VFPv2 game code; abort names the insn if hit — cost: a later fix if the game uses one.
Note for Plan 2 (threads): exclusive monitor must be cleared (excl_valid=0) on every guest thread switch, since STREX is not host-atomic; the big guest lock makes this sufficient.
Task 6: reviewer dispatched (opus)
Task 6: review (opus) Needs fixes — 4 Important: (1) SMMLA/SMMLS int64 overflow UB; (2) oracle passes regardless of skipped cases; (3) FZ flushes after rounding; (4) fesetround per op: C UB without FENV_ACCESS + very slow since 3DS threads run RZ+FZ+DN (FPSCR ~0x03C00000)
Ruling (finding 4, design): replace per-op fesetround with host-FP-environment mirroring. arm_exec_vfp.h gains `static inline void arm_fpenv_sync(const CPUContext* c)` that sets host MXCSR rounding (RMode map RN->00, RP->10, RM->01, RZ->11), FTZ and DAZ from FPSCR.FZ, all exceptions masked (x86 via _mm_getcsr/_mm_setcsr under #if defined(__x86_64__)||defined(_M_X64); other hosts: #error for now). VMSR FPSCR writes call it; the runtime calls it at guest thread entry; svc_dispatch (Plan 2) must save host MXCSR, run HLE with host defaults, restore. VFP arithmetic then runs natively; DN mode forces any NaN result to 0x7FC00000 / 0x7FF8000000000000; the existing ARM NaN-propagation path stays for DN=0. VCVT toward-zero stays an explicit truncation; VCVTR uses the host mode (lrint). — why: per-op fenv switching costs ~100+ host cycles per guest FP op on the hot path — cost if wrong: host code called while guest env is active sees RZ rounding (mitigated by save/restore at HLE boundary).
Ruling (finding 3): with hardware FTZ/DAZ, tininess detection follows the host (x86) instead of ARM's before-rounding rule; accept this rare edge-case difference (values within one ulp of 2^-126) for performance — oracle may exclude cases whose exact result lies in [min_normal*(1-2^-24), min_normal) with a comment — cost if wrong: last-bit differences on near-denormal results.
Task 6: minor (deferred): NaN tolerance in oracle hides NaN bugs (compare exactly when DN=1); ldst template never generates LDRSB; dead code in oracle (duplicate return, `and False`, unreachable LDRD checks); R15-dest and PC-relative VLDR only hand-tested; loose VMOV core-pair match (bits 7:6, bit4); fabstyle_armtest always built, no BUILD_TESTING guard; VCVT under LEN!=0 unimplemented
Task 6: fix round 1 dispatched (resume implementer) — findings 1,2 + rulings for 3,4
Task 6: fix round 1 implementer DONE_WITH_CONCERNS 58a471b (oracle 2000/2000 compared per class x5, 0 unimpl, 0 faults, 0 disc)
Note for Task 9/10: LLVM may constant-fold VFP ops ignoring FTZ/DAZ; arm_exec_vfp.h has #pragma STDC FENV_ACCESS ON (clang uses constrained FP there). Task 9 must not compile generated code with fast-math; verify with a fixture that a denormal-producing VMUL on constants obeys FZ.
Task 6: scoped re-review dispatched (sonnet)
Task 6: fix round 1/5 (4 addressed, 0 open — SMMLA UB, strict oracle, FP env mirroring; commits 99cc4b4..58a471b)
Task 6: minor (deferred): vcvtr doctest sets fpscr without SYNC; FENV_ACCESS pragma ignored by GCC (clang-only today); FP exception flags never set
Task 6: complete (commits dc9c39f..58a471b, review clean)
Ruling R11: interp_run stops when pc == stop_pc AND r[13] == the SP at entry (AAPCS callee restores SP) — prevents a recursive interpreted function from stopping early at an inner return to the same address — cost: none.
Ruling R12: Thumb target -> new `void fab_fatal_thumb(uint32_t addr)` in src/runtime/unimplemented.cpp printing `unimplemented: thumb at 0x%08X`, exit code 4 (fab_unimplemented only takes an insn).
Task 7: dispatched implementer (sonnet), base 58a471b; reviewer opus
Ruling (user request 2026-12-10): from Task 8 on, implementers = haiku, reviewers = haiku (sonnet for Task 9 diff test), final review = sonnet; implementers must draft via local LLM one function per request (<=40 lines), split further on timeout. Task 7 (already running on sonnet) left to finish.
Ruling (user correction): reviewers stay opus (task, re-review and final). Implementers haiku + local LLM micro-requests.
Task 7: implementer DONE 867db92; reviewer dispatched (opus)
Task 7: review (opus) Approved, 0 Critical/Important.
Task 7: minor (deferred): UNPREDICTABLE PC writes (MRS/CLZ/SWP/LDRH/LDRD/mul/media Rd=15) silently ignored -> add r[15]!=pc+8 check -> fab_unimplemented; CMP/CMN/TST/TEQ with Rd=15 misclassified as PC write; Thumb target skips INTERP log line; tests missing: SP half of R11, log-once, native tail call, untaken BL, LDR/LDM pc thumb, BLX imm; dispatch.h never compiled as C
Note for Task 9: svc_dispatch pc argument = address of the SVC instruction itself.
Task 7: complete (commits 58a471b..867db92, review clean)
Task 8: dispatched implementer (haiku + local LLM), base 867db92
Task 8: implementer DONE_WITH_CONCERNS fefdc9a — found 1662 jp functions, lowered test threshold to 1500; claimed text = 136k words (wrong: 0x1841FC/4 = 397,439 words).
Controller check: 1568 unique BL targets, 4121 `push {..,lr}` (0xE92D4xxx) in text -> prologue and pointer-scan sources are barely contributing. Ruling: threshold stays >= 4000 (spec); discovery bug, not spec bug — cost: none.
Ruling: jump tables with any non-AL condition (game uses ldrcc pc,[pc,rX,lsl #2], 48 sites) accepted.
Ruling: commit trailer stays "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>" (user-configured attribution).
Task 8: fix round 1 dispatched (resume implementer)
Task 8: fix round 1 implementer DONE 8297912 — jp 6751 functions (BL 3169, ptr 1915, prologue 1666), 202 jump tables, 91.9% text covered, 3.9 s.
Correction: controller's 1568 BL-target count was itself wrong (compared VA targets against a file-offset bound).
Ruling (plan defect): addresses are VAs. Text VA range = [0x100000, 0x2841FC); Image.in_text must cover VA [0x100000, 0x285000) (incl. page padding). The patch code cave is file offset 0x184200 = VA [0x284200, 0x285000) — the plan's "[0x184200, 0x185000)" was a file-offset/VA mix-up. en_variant_discovers_code_cave must check VA [0x284200, 0x285000). Suspicious: en count == jp count (6751) — reviewer to check.
Task 8: reviewer dispatched (opus) on full task range 867db92..8297912
Task 8: review (opus) Needs fixes — Important: (1) cave test vacuous (checks file-offset range; en cave VA 0x284200.. unmapped, `bl 0x284F80` from 0x1E6178 dropped); (2) 570 fallthrough edges into another function's start silently dropped; (3) 18 ldrlo/ldrcc dispatches unresolved (cmp >4 insns back)
Task 8: minor (deferred): add pc,pc,ip,lsl#2 at 0x15D7B4 unhandled; ldr pc,[sp],#imm classified ldr_pc not ret; reads_pc false positives (MRS/CLZ/LDREX/UXT*/extra ldst imm); cond 0xF bits27:24=1111 labelled svc; pointer-scan false starts (17 intra-fn b targets, 156 inside bodies) -> not_starts pass later; jump_table bound imm+1 for non-cc conds; img.word near text end can raise; JSON omits insns
Task 8: fix round 2 dispatched (resume implementer)
Task 8: fix round 2 implementer DONE 749d533 — en 6791 fn (40 cave starts), 221 tables, 570 fallthrough, 0 unresolved; re-review (opus) dispatched
Task 8: fix round 2/5 (3 addressed, 0 open — cave VA range, fallthrough edges, distant cmp; commits 8297912..749d533). 221 tables = 219 unique (2 shared by two bodies).
Task 8: minor (deferred): cmp_bound doesn't stop at incoming branch target / bl / mul,movw,movt,ldm writes to rX / vmrs flags (no real-ROM hits); jp-no-cave test checks starts only; no test for scan stop
Task 8: complete (commits 867db92..749d533, review clean)
Task 9: dispatched implementer (haiku + local LLM), base 749d533; reviewer opus
Task 9: implementer DONE e1e64bc (30 fixtures x 200 seeds, 0 mismatch; full ROM emit 4.9 s, compile ~112 s; compiler barrier after VFP ops for FZ folding; concern: interpreter side calls native callees). Ruling: commit trailer from subagent's own attribution reminder accepted. Reviewer (opus) dispatched
Task 9: review (opus) Needs fixes — Important (plan-mandated lowering): non-ret PC writes lowered `dispatch_indirect; return;` break 66 ROM sites: 6 `ldr pc,[sp],#0x14` returns (classified ldr_pc) and 60 computed calls `add lr,pc,#4; ldr r8,[..]; add pc,r8,r3` (return skips epilogue).
Ruling (plan defect, Task 9 + Task 8 code): (a) classify any post-indexed `ldr pc,[sp],#+imm` as ret; (b) computed-call idiom: a PC write whose LR was set earlier in the same block to (pc-write addr + 4) via `add lr,pc,#imm` / `mov lr,pc`, with no LR write in between, is an indirect CALL — discover continues the walk after it, emitter lowers as `dispatch_indirect(c, target);` and continues; (c) all other non-ret, non-table PC writes lower to `dispatch_jump(c, target, lr0, sp0); return;` where lr0/sp0 are captured at function entry (only in functions that need them): if target is a known start → call it (tail call) else interpret from target until pc==lr0 && sp==sp0 (new interp_run variant taking stop_sp). — why: mid-function computed jumps executed by interp_run with SP-at-jump would never meet the stop condition — cost if wrong: an extra interpreted path on rare sites.
Task 9: minor folded into round 1: barrier uses asm memory clobber under __clang__/__GNUC__ first; jump-table default -> dispatch path; fixture address check must fail if not run.
Task 9: minor (deferred): FPSCR not compared; jump-table default never exercised; no fixtures for conditional ret/bx/ldr pc, non-ret ldm_pc, conditional svc; FZ always 1, VFP inputs mostly finite; blx_imm passes bit0-set address; misleading fixture comments; CMake lists only funcs_000.c output; manifest jump_tables keys may collide
Task 9: fix round 1 dispatched (resume implementer)
Task 9: fix round 1 implementer DONE 643d8f5 (33 fixtures, 0 mismatch; ROM 6753 fn, 7237 ret, 246 computed calls, 522 dispatch_jump; compile 112.8 s). Re-review (opus) dispatched
Task 9: fix round 1/5 (4 addressed, 0 open — ldr pc,[sp],#imm ret; computed-call predicate; dispatch_jump; barrier/default/FZ check; commits 93fa26c..643d8f5). 246 computed calls = 102 unique sites, spot-checked genuine. 6753 fn explained (2 new bl targets past computed calls).
Task 9: minor (deferred): may_write_lr misses writeback Rn=14 / STM lr! / media Rd bits19:16 (0 ROM hits)
Ruling (out-of-scope observations, load-bearing, carried into Task 10 as a first separate commit): (1) dispatch_jump: first `if (target==lr0 && r13==sp0) return;`; known start: `ret=r14; fn(c); if (ret!=lr0 || r13!=sp0) interp_run_until(c, ret, lr0, sp0);` (5 ROM sites 0x16D850..0x16DE3C with r14!=lr0); (2) functions containing an LR setter (`add/mov lr,pc…`) that does not match is_computed_call (36 setters, hand-written region ~0x16D5E4–0x16DE28: local subroutine calls via add lr,pc + b) are emitted as interpreter thunks `func_X(c){ interp_run(c, X, c->r[14]); }` — why: correctness over speed for a few hand-asm routines — cost if wrong: those routines run interpreted (slower).
Task 9: complete (commits 749d533..643d8f5, review clean)
Task 10: dispatched implementer (haiku + local LLM), base 643d8f5; reviewer opus
Task 10: implementer DONE e749a13 (Step 0) + b39a985 — boot: SVC 0x21 at 0x00104B30, 0 fallbacks; 48 thunks; en data-as-code at 0x284420 worked around. Reviewer (opus) dispatched
Task 10: review (opus) Needs fixes — Important: (1) `mov lr,pc` mask bug classify.py:141 (0x0FFF0FFF clears Rd) -> 19 false thunks; (2) has_lr_local_call scans outside body + accepts non-dataproc encodings -> 8 thunks on literal/table words, 3 on setter at start-4; (3) svc_trap.cpp in src/runtime (fabstyle_runtime; armtest DLL silently links it) — must be src/platform, exe-only. Expected genuine thunks after fix: 18 (6 x 3 copies of decoder at 0x16D5E4/0x173BE4/0x17A1E4). First SVC 0x21 at 0x104B30 confirmed genuine (svcCreateAddressArbiter wrapper).
Task 10: minor (deferred): out-of-text b target -> should be fault stub not dispatch_indirect; en patch-cave string pointers seeded as starts (need en not_starts/decode filter); 16-insn window vs ruling wording; `ldr lr,=cont; b sub` unguarded; CMake BYPRODUCTS missing + en gen doesn't DEPEND on code.ips; text/rodata mapped writable; stack_size hard-coded; no runtime sha256 check vs manifest
Task 10: fix round 1 dispatched (resume implementer)
Task 10: fix round 1 implementer DONE c55fe3e — 18 thunks jp/en, boot unchanged, jp 6756 fn (conditional computed calls now recognised). Re-review (opus) dispatched
Task 10: fix round 1/5 (4 addressed, 0 open — mov lr,pc mask, body-scoped setter scan, svc_trap to platform, out-of-text b fault stub; commits b39a985..c55fe3e). 18 thunks confirmed; 6756 fn caused by mask fix (genuine).
Task 10: minor (deferred): conditional setter + same-cond PC write doesn't check flag setter in between (1 jp site, safe); is_lr_pc_setter still accepts compare S=1 with Rd=14; out-of-text bl/blx_imm still dispatch_indirect; CMake configure-time glob of generated .c needs 2nd build after file-count change (pre-existing)
Task 10: complete (commits 643d8f5..c55fe3e, review clean)
Controller verification (final): build ok, ctest 2/2, pytest 56 passed, fabstyle_jp.exe boot -> SVC 0x21 at 0x00104B30, exit 0. Final review (opus) running.
Final review (opus): Ready after must-fix — Important: (1) generated returns lack spec §5.2 return-target check; (2) CMake: generated .c not OUTPUT/BYPRODUCTS, DEPENDS incomplete, jp/en variants race on shared VAR_DIR; (3) GUEST FAULT pc= misleading in recompiled code; (4) emitter helper_for duplicates arm_exec_normal class decode (R4 deviation, unrecorded); (5) README lacks what user must supply.
Ruling (R4 amendment, recorded late — decided at Task 9 dispatch): emitter selects the class helper in Python for compile time (~367k insns would inline the full decoder); single-source guarantee restored by a C `arm_class_of(insn)` that arm_exec_normal itself switches on, exported by fabstyle_armtest, plus a randomized pytest cross-check against helper_for — cost if wrong: generated code calls a wrong helper for a class the diff fixtures don't cover.
Ruling (final review 1): implement the return-target check now (lr0 compare, else dispatch_jump) — why: safety net for every remaining LR-pattern hole — cost: one compare per return.
Final fix wave dispatched (one implementer, haiku + local LLM): Important 1-5 + minors: .superpowers/ in .gitignore, stale /src/recompiled rules, AGENT.md accuracy, dispatch_indirect Thumb check before lookup, jp-only tests not requiring mods_path.
Final fix wave DONE c55fe3e..f27f492 (6 commits); scoped re-review (opus) dispatched
Final fix wave re-review (opus): all addressed, 0 open. Final review clean.
