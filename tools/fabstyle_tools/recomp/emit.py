"""C emitter for the static recompiler (ARMv6K ARM state).

Each guest instruction becomes one C statement built from the shared class helpers in
include/fabstyle/arm_exec.h, so the generated code and the interpreter share semantics.
"""
import hashlib
import json
from pathlib import Path

from .classify import has_lr_local_call, is_computed_call
from .discover import Function
from .image import TEXT_BASE, TEXT_END, Image

MAX_FUNCS_PER_FILE = 500
TERMINAL_KINDS = ("b", "ret", "bx", "dp_pc", "ldr_pc", "ldm_pc", "undef")
BX_MASK = 0x0FFFFFF0
BX_BASE = 0x012FFF10


def helper_for(insn: int):
    """Class helper name (as in arm_exec_normal), "UNIMPL", or None for a hint (PLD)."""
    insn &= 0xFFFFFFFF
    if (insn >> 28) == 0xF:
        if insn == 0xF57FF01F:
            return "excl"
        if (insn & 0xFF70F000) == 0xF550F000 or (insn & 0xFF70F010) == 0xF750F000:
            return None
        return "UNIMPL"
    t = (insn >> 25) & 7
    if t == 0:
        if (insn & 0x90) == 0x90:
            if (insn & 0x0F8000F0) in (0x90, 0x00800090):
                return "multiply"
            if (insn & 0x0FB00FF0) == 0x01000090:
                return "misc"
            if (insn & 0x0F800FF0) == 0x01800F90 or (insn & 0x0F900FFF) == 0x01900F9F:
                return "excl"
            if insn & 0x60:
                return "ldst"
            return "UNIMPL"
        elif (insn & 0x0F900000) == 0x01000000:
            if insn & 0x80:
                return "multiply"
            s = (insn >> 4) & 7
            if s in (0, 1):
                return "misc"
            if s == 5:
                return "media"
            return "UNIMPL"
        return "dataproc"
    if t == 1:
        if (insn & 0x0F900000) == 0x03000000:
            return "misc" if (insn & 0x0FB00000) == 0x03200000 else "UNIMPL"
        return "dataproc"
    if t == 2:
        return "ldst"
    if t == 3:
        return "media" if (insn & 0x10) else "ldst"
    if t == 4:
        return "ldstm"
    if t == 5:
        return "UNIMPL"
    if t == 6:
        return "vfp"
    if insn & (1 << 24):
        return "UNIMPL"
    if ((insn >> 8) & 0xF) == 0xF:
        return "cp15"
    return "vfp"


def helper_stmt(a: int, word: int, cls):
    """C statement running the class helper for the word at a (pc = a + 8), or None."""
    if cls == "UNIMPL":
        return f"fab_unimplemented(0x{word:08X}u);"
    if cls is None:
        return None
    return f"arm_exec_{cls}(ctx, 0x{word:08X}u, 0x{a + 8:08X}u);"


def pc_lower(kind: str, word: int, call: bool, ret_label: bool = True) -> list:
    """Lowering of a PC write that is not a plain return: indirect call or computed jump."""
    d = "ctx->r[15] & ~3u" if kind == "dp_pc" else "ctx->r[15]"
    if kind == "bx":
        d = f"ctx->r[{word & 15}]"
    if call:
        return [f"dispatch_indirect(ctx, {d});"]
    return [f"dispatch_jump(ctx, {d}, lr0, sp0);", "return;"]


def ret_stmts(word: int, h) -> list:
    """Statements for a return: run the helper, then return to lr0 or dispatch the target."""
    tgt = "ctx->r[14]" if h is None else "ctx->r[15]"
    out = [h] if h else []
    out.append(f"if ({tgt} != lr0) {{ dispatch_jump(ctx, {tgt}, lr0, sp0); return; }}")
    out.append("return;")
    return out


def leaf_lines(a: int, cond: int, kind: str, word: int, target, is_tail: bool,
               known: set, cls, call: bool = False) -> list:
    """C statement lines for one instruction at address a (pc = a + 8)."""
    h = helper_stmt(a, word, cls)

    def G(stmts):
        stmts = [s for s in stmts if s]
        if cond in (14, 15):
            return list(stmts)
        return [f"if (arm_cond_pass(ctx, {cond})) {{"] + ["    " + s for s in stmts] + ["}"]

    if kind == "normal":
        return G([h]) if h else []
    if kind == "b":
        if not (TEXT_BASE <= target < TEXT_END):   # branch out of the image: fault, never dispatch
            return G([f"fab_unimplemented(0x{word:08X}u);", "return;"])
        if is_tail:
            inner = ([f"func_{target:08X}(ctx);", "return;"] if target in known
                     else [f"dispatch_indirect(ctx, 0x{target:08X}u);", "return;"])
        else:
            inner = [f"goto L_{target:08X};"]
        return G(inner)
    if kind == "bl":
        callee = (f"func_{target:08X}(ctx);" if target in known
                  else f"dispatch_indirect(ctx, 0x{target:08X}u);")
        return G([f"ctx->r[14] = 0x{a + 4:08X}u;", callee])
    if kind == "blx_imm":
        return [f"fab_fatal_thumb(0x{target:08X}u);"]
    if kind == "svc":
        return G([f"svc_dispatch(ctx, 0x{word & 0xFFFFFF:06X}u, 0x{a:08X}u);"])
    if kind == "undef":
        return G([f"fab_unimplemented(0x{word:08X}u);"])
    if kind == "blx_reg":
        m = word & 15
        return G([f"{{ uint32_t t = ctx->r[{m}]; ctx->r[14] = 0x{a + 4:08X}u; "
                  f"dispatch_indirect(ctx, t); }}"])
    if kind == "bx":
        return G(pc_lower("bx", word, call))
    if kind == "ret":
        return G(ret_stmts(word, h))
    if kind in ("dp_pc", "ldr_pc", "ldm_pc"):
        return G(([h] if h else []) + pc_lower(kind, word, call))
    return []


def cls_for(word: int, kind: str):
    """Helper class for a leaf; bx/blx register forms never use the normal decoder."""
    if kind not in ("normal", "ret", "dp_pc", "ldr_pc", "ldm_pc"):
        return None
    if (word & BX_MASK) in (BX_BASE, BX_BASE + 0x20):
        return None
    return helper_for(word)


def body_lines(f: Function, known: set, call_at) -> list:
    """C lines for one function body, in address order (labels, jump tables, tails).

    call_at(addr, kind) -> bool tells whether a PC write is an indirect call (shared with discovery).
    """
    insns = f.insns
    labels = {i.target for a, i in insns.items()
              if i.kind == "b" and a not in f.tail_calls and i.target in insns}
    labels |= {t for tbl in f.jump_tables.values() for t in tbl if t in insns}
    entry_first = f.start in insns and f.start != min(insns)
    if entry_first:
        labels.add(f.start)
    out = []
    if entry_first:
        out.append(f"goto L_{f.start:08X};")
    for a in sorted(insns):
        i = insns[a]
        if a in labels:
            out.append(f"L_{a:08X}: ;")
        call = i.kind in ("dp_pc", "ldr_pc", "bx") and call_at(a, i.kind)
        if i.kind in ("dp_pc", "ldr_pc") and a in f.jump_tables and i.cond != 14:
            cls = cls_for(i.word, i.kind)
            out.append(f"if (arm_cond_pass(ctx, {i.cond})) {{")
            out.append(f"    switch (ctx->r[{i.word & 15}]) {{")
            for idx, t in enumerate(f.jump_tables[a]):
                if t in insns:
                    jump = f"goto L_{t:08X};"
                elif t in known:
                    jump = f"func_{t:08X}(ctx); return;"
                else:
                    jump = f"dispatch_indirect(ctx, 0x{t:08X}u); return;"
                out.append(f"        case {idx}: {jump}")
            # index out of range while the condition passed: run the instruction, then lower it
            default = [helper_stmt(a, i.word, cls)] + pc_lower(i.kind, i.word, call)
            out.append("        default: " + " ".join(s for s in default if s))
            out.append("    }")
            out.append("}")
        else:
            cls = cls_for(i.word, i.kind)
            # a branch to an address outside this function is a tail jump, not a goto
            is_tail = a in f.tail_calls or (i.kind == "b" and i.target not in insns)
            out.extend(leaf_lines(a, i.cond, i.kind, i.word, i.target,
                                  is_tail, known, cls, call))
            if cls == "vfp":
                # Stops the C optimizer folding VFP ops on constants it saw stored into ctx
                # (it ignores FPSCR.FZ, which only the host MXCSR mirror applies at run time).
                out.append("FAB_COMPILER_BARRIER();")
        terminal = i.kind in TERMINAL_KINDS and not call
        falls = not (i.cond == 14 and terminal)
        if falls and (a + 4) not in insns:
            if a + 4 in known:
                out.append(f"func_{a + 4:08X}(ctx); return;")
            else:
                out.append(f"dispatch_indirect(ctx, 0x{a + 4:08X}u); return;")
    return out


FILE_HEADER = ('#include "funcs.h"\n#include "fabstyle/arm_exec.h"\n#include "fabstyle/arm_exec_vfp.h"\n'
               '#include "fabstyle/dispatch.h"\n#include "fabstyle/mem.h"\n\n'
               '#if defined(__clang__) || defined(__GNUC__)\n'
               '#define FAB_COMPILER_BARRIER() __asm__ __volatile__("" ::: "memory")\n'
               '#elif defined(_MSC_VER)\n#include <intrin.h>\n'
               '#define FAB_COMPILER_BARRIER() _ReadWriteBarrier()\n'
               '#else\n#define FAB_COMPILER_BARRIER() ((void)0)\n#endif\n\n')


def thunk_text(a: int) -> str:
    """Interpreter thunk: run the function from its start until it returns to r14."""
    return (f"void func_{a:08X}(CPUContext* ctx)\n{{\n"
            f"    interp_run_c(ctx, 0x{a:08X}u, ctx->r[14]);\n}}\n")


def func_text(f: Function, known: set, call_at, thunk: bool = False) -> str:
    """Full C definition of one guest function (an interpreter thunk when `thunk`)."""
    if thunk:
        return thunk_text(f.start)
    lines = body_lines(f, known, call_at)
    if any("dispatch_jump(" in ln for ln in lines):
        lines = ["const uint32_t lr0 = ctx->r[14], sp0 = ctx->r[13];"] + lines
    body = "\n".join("    " + ln for ln in lines)
    return f"void func_{f.start:08X}(CPUContext* ctx)\n{{\n{body}\n}}\n"


def split_chunks(starts: list, size: int = MAX_FUNCS_PER_FILE) -> list:
    """Group sorted function starts into chunks of at most `size`."""
    return [starts[i:i + size] for i in range(0, len(starts), size)]


def emit_all(code: bytes, funcs: dict, out_dir) -> dict:
    """Write funcs_NNN.c, func_table.c, funcs.h and manifest.json into out_dir."""
    out_dir = Path(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    starts = sorted(funcs)
    known = set(starts)
    img = Image(code)

    def call_at(a, kind):
        return is_computed_call(img.word, a, kind)

    def is_thunk(s):
        return has_lr_local_call(funcs[s].insns, img.word)

    protos = []
    for n, chunk in enumerate(split_chunks(starts)):
        text = FILE_HEADER + "\n".join(func_text(funcs[s], known, call_at, is_thunk(s))
                                       for s in chunk)
        (out_dir / f"funcs_{n:03d}.c").write_text(text, encoding="utf-8")
        protos += [f"void func_{s:08X}(CPUContext* ctx);" for s in chunk]
    header = ('#ifndef FABSTYLE_FUNCS_H\n#define FABSTYLE_FUNCS_H\n'
              '#include "fabstyle/cpu_context.h"\n#ifdef __cplusplus\nextern "C" {\n#endif\n'
              + "\n".join(protos) + "\n#ifdef __cplusplus\n}\n#endif\n#endif\n")
    (out_dir / "funcs.h").write_text(header, encoding="utf-8")
    rows = ",\n".join(f"    {{0x{s:08X}u, func_{s:08X}}}" for s in starts)
    table = ('#include "funcs.h"\n#include "fabstyle/dispatch.h"\n\n'
             f"const FuncEntry g_func_table[] = {{\n{rows}\n}};\n"
             f"const size_t g_func_count = {len(starts)};\n"
             f'const char g_code_sha256[] = "{hashlib.sha256(code).hexdigest()}";\n')
    (out_dir / "func_table.c").write_text(table, encoding="utf-8")
    manifest = {
        "code_sha256": hashlib.sha256(code).hexdigest(),
        "function_count": len(starts),
        "thunks": [f"0x{s:08X}" for s in starts if is_thunk(s)],
        "jump_tables": {f"0x{a:08X}": [f"0x{t:08X}" for t in ts]
                        for f in funcs.values() for a, ts in f.jump_tables.items()},
    }
    (out_dir / "manifest.json").write_text(json.dumps(manifest, indent=1), encoding="utf-8")
    return manifest
