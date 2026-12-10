"""Function discovery over the ARM text of a code.bin image."""
import json
import sys
from dataclasses import dataclass, field
from pathlib import Path

from .classify import branch_imm, classify, decodes
from .image import Image, TEXT_BASE, TEXT_END, RODATA_BASE, RODATA_SIZE, DATA_BASE, DATA_SIZE

ENTRY = 0x100000
OVERRIDES_PATH = Path(__file__).parent / "overrides" / "common.json"


@dataclass
class Function:
    start: int
    blocks: list = field(default_factory=list)
    insns: dict = field(default_factory=dict)
    jump_tables: dict = field(default_factory=dict)
    tail_calls: set = field(default_factory=set)
    source: str = ""


def cmp_bound(img, addr: int, reg: int):
    """N (= imm + 1) from a preceding `cmp rReg, #imm`, or None."""
    want = 0x03500000 | (reg << 16)
    for i in range(1, 5):
        try:
            w = img.word(addr - 4 * i)
        except ValueError:
            return None
        if (w & 0x0FFFF000) == want and (w & 0xF00) == 0:
            return (w & 0xFF) + 1
    return None


def jump_table(img, addr: int, insn: int):
    """Targets of an addls/ldrls (or ldrcc) pc-indexed dispatch at addr, or None.

    The real ROM uses `ldrcc pc,[pc,rX,lsl #2]` after `cmp rX,#N` (N entries), while
    `addls`/`ldrls` after `cmp rX,#N` give N+1 entries; cond 0xE dispatches are not
    bounded by a cmp and are ignored.
    """
    cond = insn >> 28
    if cond == 14:
        return None
    reg = insn & 0xF
    n = cmp_bound(img, addr, reg)
    if n is None:
        return None
    if cond == 3:  # cc: x < N, so N entries (cmp gives N)
        n -= 1
    if n <= 0:
        return None
    base = addr + 8
    if (insn & 0x0FFFFFF0) == 0x008FF100:  # add pc, pc, rX, lsl #2 -> table of B words
        out = []
        for i in range(n):
            r = branch_imm(base + 4 * i, img.word(base + 4 * i))
            if r is None or r[0] != "b":
                return None
            out.append(r[1])
        return out
    if (insn & 0x0FFFFFF0) == 0x079FF100:  # ldr pc, [pc, rX, lsl #2] -> address table
        out = [img.word(base + 4 * i) for i in range(n)]
        if not all(img.in_text(t) for t in out):
            return None
        return out
    return None


def walk_function(img, start: int, starts: set, callees: set) -> Function:
    f = Function(start=start)
    stack, seen, ends = [start], set(), set()
    while stack:
        a = stack.pop()
        if a in seen or not img.in_text(a):
            continue
        if a != start and _is_prologue(img.word(a)):  # next function begins here
            continue
        seen.add(a)
        ins = classify(a, img.word(a))
        f.insns[a] = ins
        cond, k = ins.cond, ins.kind
        if k == "undef":
            ends.add(a + 4)
            continue
        if k in ("dp_pc", "ldr_pc"):
            tbl = jump_table(img, a, ins.word)
            if tbl is not None:
                f.jump_tables[a] = tbl
                stack.extend(tbl)
                if cond == 14:
                    ends.add(a + 4)
                    continue
                stack.append(a + 4)
                continue
        if k == "b":
            t = ins.target
            if t != start and t in starts:
                f.tail_calls.add(a)
            else:
                stack.append(t)
            if cond == 14:
                ends.add(a + 4)
            else:
                stack.append(a + 4)
            continue
        if k == "bl":
            callees.add(ins.target)
            stack.append(a + 4)
            continue
        if k in ("blx_imm", "blx_reg", "svc", "normal"):
            stack.append(a + 4)
            continue
        if cond == 14:  # ret, bx, ldr_pc, ldm_pc, dp_pc: path ends
            ends.add(a + 4)
            continue
        stack.append(a + 4)
    bset = {start} | ends
    for ins in f.insns.values():
        if ins.kind == "b":
            bset.add(ins.target)
    f.blocks = sorted(x for x in bset if x in f.insns)
    return f


def _is_prologue(w: int) -> bool:
    return (w & 0xFFFF4000) == 0xE92D4000


def new_prologue_starts(img, covered: set, known: set) -> set:
    """push {..., lr} words in text that are not inside a known body and not known starts."""
    return {a for a in range(TEXT_BASE, TEXT_END, 4)
            if _is_prologue(img.word(a)) and a not in covered and a not in known}


def pointer_starts(img) -> set:
    """Words in .rodata and .data that point into .text and decode as an instruction."""
    out = set()
    for base, size in ((RODATA_BASE, RODATA_SIZE), (DATA_BASE, DATA_SIZE)):
        for a in range(base, base + size - 3, 4):
            v = img.word(a)
            if img.in_text(v) and v % 4 == 0 and decodes(img.word(v)):
                out.add(v)
    return out


def discover(img: Image, overrides: dict) -> dict:
    """Return {start: Function}. Sources, in order: entry/extra, pointers, BL targets,
    then push-lr prologues not inside an already-discovered body (iterated to a fixpoint)."""
    not_starts = set(overrides.get("not_starts", []))
    source = {ENTRY: "entry"}
    for x in overrides.get("extra_starts", []):
        source.setdefault(x, "extra")
    for x in pointer_starts(img):
        source.setdefault(x, "pointer")
    seeds = {x for x in source if img.in_text(x) and x not in not_starts}
    starts = set(seeds)
    funcs = {}
    covered = set()
    pending = sorted(starts)
    while True:
        while pending:
            s0 = pending.pop()
            if s0 in funcs:
                continue
            callees: set = set()
            f = walk_function(img, s0, starts, callees)
            f.source = source.get(s0, "bl")
            funcs[s0] = f
            covered |= set(f.insns)
            for c in callees:
                if c not in starts and c not in not_starts and img.in_text(c):
                    starts.add(c)
                    source[c] = "bl"
                    pending.append(c)
        cand = new_prologue_starts(img, covered, starts) - not_starts
        if not cand:
            break
        for c in cand:
            starts.add(c)
            source[c] = "prologue"
        pending = sorted(cand)
    # Second pass: re-walk with the final start set so tail calls are complete.
    final = {}
    for s0 in sorted(funcs):
        f = walk_function(img, s0, starts, set())
        f.source = funcs[s0].source
        final[s0] = f
    return final


def load_overrides(path: Path = OVERRIDES_PATH) -> dict:
    return json.loads(Path(path).read_text(encoding="utf-8"))


def to_json(funcs: dict) -> dict:
    return {
        "functions": {
            f"0x{s:08X}": {
                "blocks": [f"0x{b:08X}" for b in f.blocks],
                "jump_tables": {f"0x{a:08X}": [f"0x{t:08X}" for t in ts]
                                for a, ts in f.jump_tables.items()},
                "tail_calls": [f"0x{a:08X}" for a in sorted(f.tail_calls)],
                "source": f.source,
            }
            for s, f in funcs.items()
        }
    }


def main(argv=None) -> int:
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) != 2:
        print("usage: python -I -m fabstyle_tools.recomp.discover <code.bin> <out.json>",
              file=sys.stderr)
        return 2
    img = Image(Path(argv[0]).read_bytes())
    funcs = discover(img, load_overrides())
    Path(argv[1]).write_text(json.dumps(to_json(funcs), indent=1), encoding="utf-8")
    print(f"{len(funcs)} functions")
    return 0


if __name__ == "__main__":
    sys.exit(main())
