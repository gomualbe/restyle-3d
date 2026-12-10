# Piano 1 — Fondamenta: estrazione, CPU, ricompilatore (M0–M1)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Partire dalla ROM dell'utente e arrivare a un `fabstyle.exe` che carica il codice ricompilato (variante `jp` o `en`), lo esegue in modo nativo e si ferma in modo pulito alla prima syscall, stampando un log.

**Architecture:**
- Un pacchetto Python (`tools/fabstyle_tools`) estrae la ROM e applica la patch IPS. Analizza poi il codice con Capstone ed emette C11.
- Le semantiche delle istruzioni ARM stanno in **un solo header C** (`arm_exec.h`), con funzioni `static inline` che ricevono la parola d'istruzione costante. Sia l'interprete C++ sia il codice generato chiamano quelle funzioni. Il ricompilatore gestisce solo flusso di controllo, condizioni e chiamate, quindi interprete e codice ricompilato non possono divergere sulle semantiche.
- Un indirizzo non ricompilato finisce nell'interprete.

**Tech Stack:**
- Python 3.10, pytest, capstone (BSD);
- unicorn come oracolo **solo nei test** (vedi vincoli);
- C11 e C++17;
- clang-cl (VS 2022), CMake ≥ 3.25 + Ninja;
- doctest (MIT) tramite FetchContent.

**Spec:** `docs/superpowers/specs/2026-12-10-fabstyle-pc-port-design.md`

**Piani successivi** (uno per sottosistema, ciascuno con un deliverable testabile): Piano 2 kernel e servizi di base (M2), Piano 3 GPU (M3), Piano 4 input e salvataggi (M4), Piano 5 audio con Teakra (M5), Piano 6 cutscene, y2r e diagnosi del blocco (M6), Piano 7 upscaling e rifinitura (M7).

## Global Constraints

- Codice generato in **C11**; runtime, interprete e test C++ in **C++17**.
- Nome delle funzioni generate: `func_XXXXXXXX` con 8 cifre hex maiuscole. Firma `void func_XXXXXXXX(CPUContext* ctx);`.
- Al massimo **500 funzioni** per file `.c` generato.
- La memoria guest si accede solo tramite `MEM_READ8/16/32`, `MEM_WRITE8/16/32` e `MEM_PTR` su `g_mem_base`. I puntatori guest sono sempre `uint32_t`.
- I dati del gioco non finiscono mai in git: ROM, `original_assets/*`, `patch/`, `mods/`, `build/`. Il codice generato sta solo in `build/generated/{jp,en}/`.
- `original_assets/` viene scritto solo dall'estrattore e mai modificato dopo.
- **Nessun codice GPL** nel repository né nei binari distribuiti. Dipendenze ammesse: MIT, BSD, zlib, BSL.
  - Eccezione: il pacchetto pip `unicorn` (GPLv2) è ammesso solo come oracolo a scatola chiusa nei test Python. È opzionale (`pytest.importorskip`) e mai linkato né distribuito.
- Hash di riferimento:
  - `code.bin` decompresso (`jp`): SHA-256 `584ff53761d99437638c19dc3dcbff84a4832c0f4211b0e2befdfef5e4348375`, lunghezza `0x1C9000`;
  - `code.ips` della patch v0.9.5-beta: SHA-256 `b5802567767d73b250b63d65c19298e05ca2622b160e818f33a6437652c728c1`;
  - `code.bin` patchato (`en`): SHA-256 `d44f4b99941b5104b631947a6531bba3c4d4adb3f136814dcc167053868a0f88`.
- Layout dei segmenti (dall'ExHeader):
  - `.text` 0x00100000, size 0x1841FC;
  - `.rodata` 0x00285000, size 0x3434C;
  - `.data` 0x002BA000, size 0xEB04, BSS 0x2FEE4;
  - stack 0x4000;
  - offset in `code.bin`: text 0x0, rodata 0x185000, data 0x1BA000.
- Memoria guest:
  - stack del main thread con top a 0x10000000;
  - TLS del main thread a 0x1FF82000, con command buffer IPC a TLS+0x80;
  - entry point 0x00100000.
- Mod della patch: `mods/0004000000071D00/{romfs/, exefs/code.ips}`, stesso layout di Citra.
- Python gira nel venv di progetto `.venv` (ignorato da git), con `fabstyle_tools` installato editable (`pip install -e .[dev]`). Ogni comando usa `.venv\Scripts\python -I …`, perché `-I` ignora i pacchetti utente e `PYTHONPATH` ma non il venv. Nei comandi di questo piano, `python` sta per `.venv\Scripts\python`.
- Il modello locale (LM Studio, `qwen4-35b-a3b`, contesto 16k) è usabile per bozze di parti isolate segnate **[LM]**. Ogni output va revisionato e coperto dai test del task prima del commit.

## Review Focus

1. **Indirizzo indiretto non ricompilato**, compreso il bit Thumb impostato o un target a metà di una funzione: deve finire nell'interprete con una riga di log, senza crash. Test nel Task 7 (`dispatch_unknown_target_falls_back_to_interpreter`).
2. **Accesso guest fuori dalle regioni mappate**: deve produrre un errore con indirizzo guest e PC guest, non un crash muto. Test nel Task 4 (`fault_reports_guest_address`).
3. **ROM sbagliata o già patchata** (altra regione, `code.bin` con hash diverso): l'estrattore deve fermarsi con un messaggio che riporta il product code o l'hash trovato contro quello atteso. Test nel Task 2 (`extract_rejects_wrong_product_code`).
4. **IPS applicata a una base sbagliata** (per esempio due volte): errore esplicito, mai un `code.bin` silenziosamente corrotto. Test nel Task 3 (`variant_en_rejects_wrong_base`).
5. **Codice aggiunto dalla patch a 0x184200**, oltre la fine dichiarata del `.text`: le funzioni lì dentro devono essere trovate e ricompilate nella variante `en`. Test nel Task 8 (`en_variant_discovers_code_cave`).

---

### Task 1: Scheletro del progetto e infrastruttura di build/test

**Files:**
- Create: `CMakeLists.txt` (sovrascrive quello vuoto), `CMakePresets.json`, `scripts/build.cmd`, `pyproject.toml`, `LICENSE` (MIT, titolare "restyle-3d contributors"), `README.md`, `tools/fabstyle_tools/__init__.py`, `tests/cpp/test_main.cpp`, `tests/cpp/smoke_test.cpp`, `tests/tools/test_smoke.py`
- Modify: `AGENT.md` (riscrittura)
- Delete: `src/recompiled/` (cartella vuota)

**Interfaces:**
- Produces:
  - preset CMake `win-clang` (generatore Ninja, `CMAKE_C_COMPILER=clang-cl`, `CMAKE_CXX_COMPILER=clang-cl`, build dir `build/win-clang`);
  - target `fabstyle_tests` (doctest), registrato in CTest;
  - `scripts/build.cmd [args]`: trova VS con `vswhere -latest -property installationPath`, chiama `VC\Auxiliary\Build\vcvars64.bat`, poi `cmake --preset win-clang` e `cmake --build --preset win-clang %*`.

- [ ] **Step 1: Scrivere i test smoke**
  - `tests/cpp/smoke_test.cpp`: `TEST_CASE("smoke") { CHECK(1 + 1 == 2); }`
  - `tests/tools/test_smoke.py`: `def test_package_imports(): import fabstyle_tools`
- [ ] **Step 2: Lanciarli e verificare che falliscano**
  - Run: `python -m pytest tests/tools -q`
  - Expected: FAIL (`ModuleNotFoundError: fabstyle_tools`), perché il pacchetto e `pyproject.toml` non esistono ancora.
- [ ] **Step 3: Creare lo scheletro**
  - `pyproject.toml`:
    - backend setuptools, pacchetto `fabstyle_tools` con `package-dir = {"" = "tools"}`;
    - dipendenza `capstone>=5`;
    - extra `dev = ["pytest", "unicorn>=2"]` (commento: "unicorn: test-only oracle, GPLv2, never shipped");
    - `[tool.pytest.ini_options] testpaths = ["tests/tools"]`.
  - Niente `requirements-dev.txt`: lo sostituisce l'extra `dev`.
  - `.gitignore`: aggiungere `*.egg-info/` (`.venv/` è già presente).
  - `CMakeLists.txt`: `cmake_minimum_required(VERSION 3.25)`, `project(fabstyle C CXX)`, `C_STANDARD 11`, `CXX_STANDARD 17`, FetchContent di doctest con tag v2.4.11, `enable_testing()`.
  - `AGENT.md` riscritto con:
    - i vincoli di questo piano;
    - ARMv6K senza Thumb-2;
    - HLE al livello IPC (`svc 0x32`);
    - le regole di licenza dello spec;
    - la struttura cartelle dello spec §6.
- [ ] **Step 4: Verificare**
  - Run: `py -3.10 -m venv .venv`, poi `.venv\Scripts\python -m pip install -e .[dev]`, poi `.venv\Scripts\python -I -m pytest -q`. Expected: `1 passed`.
  - Run: `cmd //c scripts\\build.cmd`, poi `ctest --preset win-clang`. Expected: `100% tests passed`.
- [ ] **Step 5: Commit** — `git add -A && git commit -m "build: project skeleton, CMake presets, doctest and pytest"`

### Task 2: Estrattore della ROM (NCSD/NCCH, BLZ, RomFS, ExHeader)

**Files:**
- Create:
  - `tools/fabstyle_tools/blz.py`
  - `tools/fabstyle_tools/ncsd.py`
  - `tools/fabstyle_tools/romfs.py`
  - `tools/fabstyle_tools/extract.py` (CLI `python -I -m fabstyle_tools.extract <rom.3ds> <out_dir>`)
  - `tests/tools/test_blz.py`, `tests/tools/test_extract.py`
  - `tests/tools/conftest.py`: fixture `rom_path`, che salta il test se `FabStyle (Japan).3ds` non è nella radice del repository

**Interfaces:**
- Produces:
  - `blz.decompress(data: bytes) -> bytes`
  - `ncsd.open_ncch(f: BinaryIO) -> Ncch`, con campi `product_code: str`, `title_id: int`, `exheader: bytes`, `exefs_offset: int`, `romfs_offset: int`
  - `ncsd.parse_exheader(raw: bytes) -> dict` con le chiavi:
    - `title`
    - `text`, `rodata`, `data`, ciascuna `{addr, pages, size}`
    - `bss_size`, `stack_size`
    - `code_compressed: bool`
    - `services: list[str]`
  - `ncsd.read_exefs(f, ncch) -> dict[str, bytes]`
  - `romfs.iter_files(f, romfs_offset) -> Iterator[tuple[str, int, int]]` che restituisce `(path, abs_offset, size)`, con path del tipo `/Msg/msgsec000.dat`
  - `ncsd.locate_ncch(f: BinaryIO) -> int`: restituisce l'offset assoluto della partizione NCCH del programma.
    - Se a 0x100 c'è il magic `NCSD`, è un `.3ds/.cci` e si usa la partizione 0.
    - Altrimenti, se `u32@0x0 == 0x2020`, è un `.cia` decriptato. I blocchi sono allineati a 64 byte, nell'ordine header, cert chain, ticket, TMD, content; il content 0 è all'offset `align64(0x2020) + align64(cert) + align64(ticket) + align64(tmd)`, con le dimensioni lette dall'header CIA a 0x08/0x0C/0x10.
    - In ogni altro caso solleva `ValueError("unsupported dump format")`.
    - Se l'NCCH trovato non ha NoCrypto, solleva `ValueError("encrypted NCCH not supported")`.
  - `extract.extract(rom: Path, out: Path) -> None`, che accetta sia `.3ds/.cci` sia `.cia` decriptato e scrive `out/exefs/code.bin` (decompresso), `out/exefs/{banner,icon,logo}.bin`, `out/exheader.json` e `out/romfs/...`

- [ ] **Step 1: Test BLZ con un vettore costruito a mano**
  - `test_blz_literals_only`: costruisce uno stream con soli letterali.
    - Payload `b"ABCDEFGH"`, scritto al contrario, preceduto dal byte di flag 0x00.
    - Footer di 8 byte: `buf_top = len(payload) + 1 + 8` con `hdr_len = 8` nel byte alto, e `orig_bottom = 0`.
    - Asserisce `decompress(stream) == b"ABCDEFGH"`.
  - `test_blz_backref`: come sopra, ma con un back-reference.
    - Flag 0x80 e coppia `(len=3, disp=3)` che ricopia `"ABC"` dopo `"ABC"`.
    - Si aspetta `b"ABCABC"`.
- [ ] **Step 2: Test d'integrazione sulla ROM** (saltati senza ROM)
  - `test_extract_code_bin`: la lunghezza di `code.bin` è `0x1C9000` e lo SHA-256 è quello dei vincoli globali.
  - `test_exheader`:
    - `title == "FabStyle"`;
    - `text == {addr: 0x100000, pages: 389, size: 0x1841FC}`;
    - `rodata.addr == 0x285000`;
    - `data == {addr: 0x2BA000, size: 0xEB04}`;
    - `bss_size == 0x2FEE4`, `stack_size == 0x4000`;
    - `"gsp::Gpu" in services`.
  - `test_romfs_listing`: 3436 file, tra cui `/Msg/msgsec000.dat` e `/Movie/3DS_FAB_OP.moflex`.
  - `locate_ncch_cia`: un CIA sintetico è composto da header 0x2020 con cert=0xA00, ticket=0x350, tmd=0xB34, seguito da un NCCH finto con magic `NCCH` e product code `CTR-P-AFVJ`. `locate_ncch` restituisce `0x2040 + 0xA00 + 0x380 + 0xB40`.
  - `locate_ncch_rejects_unknown`: 0x200 byte a zero fanno sollevare `ValueError` con il messaggio "unsupported dump format".
  - `extract_rejects_wrong_product_code`: una copia di header NCCH con product code alterato fa sollevare `ValueError` con un messaggio che contiene `"CTR-P-AFVJ"`.
- [ ] **Step 3: Verificare che falliscano** — `python -m pytest tests/tools -q`, con fallimenti per import.
- [ ] **Step 4: Implementare**
  - **NCSD**: partizione 0 a `offset_units*0x200`.
  - **NCCH**:
    - product code a 0x150, title ID a 0x118, ExHeader a NCCH+0x200 (0x400 byte);
    - ExeFS e RomFS a 0x1A0 e 0x1B0, in unità da 0x200;
    - flag NoCrypto: bit 0x04 del byte 0x18F; se è assente, `ValueError("encrypted NCCH not supported")`.
  - **ExHeader**:
    - SCI con nome a 0x0, flag a 0xD (bit0 = compressed);
    - text/ro/data a 0x10/0x20/0x30 come `<III>` (addr, pages, size), stack a 0x1C, bss a 0x3C;
    - servizi ACI a 0x250, 34 voci da 8 byte.
  - **ExeFS**: header 0x200 con 10 voci `(name[8], off, size)`; dati a ExeFS+0x200.
  - **RomFS**:
    - IVFC: level-3 block size `1 << u32 @0x4C`;
    - inizio del livello 3 = `align(0x60 + u32@0x08, blocksize)`;
    - header L3 `<10I>`: directory e file metadata con la struttura `(parent, sibling, child, file, next, namelen)` / `(parent, sibling, u64 data_off, u64 size, next, namelen)`;
    - nomi in UTF-16LE.
  - **BLZ**: decompressione all'indietro.
    - Footer `buf_top` (24 bit) + `hdr` (8 bit), poi `orig_bottom`.
    - Coppia a 16 bit: `len = (v >> 12) + 3`, `disp = (v & 0xFFF) + 3`.
- [ ] **Step 5: Verificare** — `python -m pytest tests/tools -q`, tutti PASS (quelli sulla ROM inclusi, dato che la ROM è presente). Run: `python -I -m fabstyle_tools.extract "FabStyle (Japan).3ds" original_assets`, poi controllare che `original_assets/romfs/Msg` contenga 147 file.
- [ ] **Step 6: Commit** — `git commit -m "tools: ROM extractor (NCSD/NCCH/ExeFS/RomFS, BLZ)"`

### Task 3: Patch IPS e varianti di codice

**Files:**
- Create:
  - `tools/fabstyle_tools/ips.py`
  - `tools/fabstyle_tools/variants.py` (CLI `python -I -m fabstyle_tools.variants <assets_dir> <mods_dir> <out_dir>`)
  - `tests/tools/test_ips.py`, `tests/tools/test_variants.py`

**Interfaces:**
- Produces:
  - `ips.apply(base: bytes, patch: bytes) -> bytes`: supporta record RLE e l'estensione oltre la fine. Se manca `PATCH` o `EOF` solleva `ValueError`.
  - `variants.build_variant(name: Literal["jp","en"], assets: Path, mods: Path) -> bytes`: verifica gli hash dei vincoli globali.
    - `en` legge `mods/0004000000071D00/exefs/code.ips`;
    - se la base o l'IPS hanno un hash diverso da quello atteso, solleva `ValueError` con l'hash trovato e quello atteso.
  - La CLI scrive `out_dir/code_{jp,en}.bin`. `en` viene saltata con un avviso se la mod manca.

- [ ] **Step 1: Test**
  - `test_ips_basic`: `apply(b"\0"*8, b"PATCH"+bytes([0,0,2,0,2])+b"\xAA\xBB"+b"EOF") == b"\0\0\xAA\xBB\0\0\0\0"`.
  - `test_ips_rle`: un record con size 0, run 3, valore 0x11 a offset 1 dà `b"\0\x11\x11\x11\0..."`.
  - `test_ips_extends`: un record oltre la fine allunga il buffer.
  - `variant_en_matches_hash` (salta senza ROM o patch): lo SHA-256 di `build_variant("en")` è quello patchato.
  - `variant_en_rejects_wrong_base`: applicare la patch a un `code.bin` già patchato solleva `ValueError` con "expected 584ff537" nel messaggio.
- [ ] **Step 2: Verificare che falliscano.**
- [ ] **Step 3: Implementare `ips.apply` e `variants.build_variant`.** Offset a 24 bit big-endian e size a 16 bit big-endian; size 0 indica RLE, con run a 16 bit e valore a 8 bit.
- [ ] **Step 4: Verificare** — `python -m pytest tests/tools -q`, tutti PASS.
- [ ] **Step 5: Commit** — `git commit -m "tools: IPS patching and jp/en code variants with hash gates"`

### Task 4: Memoria guest e contesto CPU

**Files:**
- Create:
  - `include/fabstyle/cpu_context.h` (C11, usabile da C++)
  - `include/fabstyle/mem.h` (C11)
  - `src/runtime/memory.hpp`, `src/runtime/memory.cpp`
  - `src/runtime/fault.cpp`
  - `tests/cpp/memory_test.cpp`
- Modify: `CMakeLists.txt`, con la libreria statica `fabstyle_runtime` (sorgenti `src/runtime/*.cpp`, include `include/`)

**Interfaces:**
- Produces (in `cpu_context.h`):

```c
typedef struct CPUContext {
    uint32_t r[16];
    uint32_t n, z, c, v, q;   /* each 0 or 1 */
    uint32_t ge;              /* 4 bits */
    uint32_t thumb;           /* 0/1 */
    uint32_t fpscr;
    union { float s[32]; double d[16]; uint32_t u32[32]; uint64_t u64[16]; } vfp;
    uint32_t excl_addr, excl_valid;
    uint32_t tls;             /* CP15 c13,c0,3 */
} CPUContext;
```

- Produces (in `mem.h`):
  - `extern uint8_t* g_mem_base;`
  - `MEM_PTR(a)`
  - `MEM_READ8/16/32(a)` e `MEM_WRITE8/16/32(a,v)` come `static inline` con `memcpy`, quindi gli accessi non allineati sono permessi;
  - `MEM_READ64` e `MEM_WRITE64` per LDRD/STRD e VFP.
- Produces (in `memory.hpp`, namespace `fab`):
  - `bool mem_init();` riserva 4 GiB + 64 KiB di guardia con `VirtualAlloc(MEM_RESERVE)` e imposta `g_mem_base`;
  - `bool mem_map(uint32_t addr, uint32_t size, bool writable);` fa il commit, arrotondato a 4 KiB;
  - `void mem_unmap(uint32_t addr, uint32_t size);`
  - `bool mem_is_mapped(uint32_t addr);`
- Produces (in `fault.cpp`): `void fault_install(CPUContext* (*current_ctx)());`
  - registra un vectored exception handler;
  - se l'access violation cade nella riserva, stampa `GUEST FAULT addr=0x%08X pc=0x%08X` su stderr e termina con codice 3.

- [ ] **Step 1: Test** (doctest)
  - `map_read_write`: `mem_map(0x08000000, 0x2000, true)`, poi `MEM_WRITE32(0x08000FFE, 0x11223344)` (attraversa una pagina) e `MEM_READ32(0x08000FFE) == 0x11223344`.
  - `little_endian_bytes`: dopo `MEM_WRITE32(a, 0x11223344)`, `MEM_READ8(a) == 0x44`.
  - `fault_reports_guest_address`: avvia `fabstyle_tests` come sottoprocesso con argomento `--fault-probe`, che legge 0x50000000 non mappato. Si aspetta exit code 3 e stderr con `addr=0x50000000`.
- [ ] **Step 2: Verificare che falliscano** (build error: header mancanti).
- [ ] **Step 3: Implementare.**
- [ ] **Step 4: Verificare** — `cmd //c scripts\\build.cmd && ctest --preset win-clang`, tutti PASS.
- [ ] **Step 5: Commit** — `git commit -m "runtime: guest memory, CPU context and fault reporting"`

### Task 5: Semantiche ARM intere (`arm_exec.h`, parte 1)

**Files:**
- Create: `include/fabstyle/arm_exec.h` (C11, solo `static inline`), `tests/cpp/arm_int_test.cpp`

**Interfaces:**
- Consumes: `CPUContext`, `MEM_*` (Task 4).
- Produces:
  - `static inline int arm_cond_pass(const CPUContext* c, uint32_t cond);`
  - `static inline uint32_t arm_reg(const CPUContext* c, uint32_t n, uint32_t pc_value);` legge un registro; per R15 usa `pc_value`, cioè l'indirizzo dell'istruzione + 8.
  - `static inline void arm_exec_dataproc(CPUContext* c, uint32_t insn, uint32_t pc);` copre i 16 opcode con shifter immediato o registro, carry dello shifter e flag con S=1. Esclude Rd=15, che è gestito dal chiamante.
  - `static inline void arm_exec_multiply(CPUContext* c, uint32_t insn);` copre MUL, MLA, UMULL, UMLAL, SMULL, SMLAL, SMULxy, SMLAxy, SMULWy, SMLAWy, SMLALxy e UMAAL.
  - `static inline void arm_exec_ldst(CPUContext* c, uint32_t insn, uint32_t pc);` copre LDR/STR/LDRB/STRB, LDRH/STRH/LDRSB/LDRSH e LDRD/STRD, in tutte le modalità di indirizzamento e writeback. Esclude il caricamento in PC, gestito dal chiamante.
  - `static inline void arm_exec_ldstm(CPUContext* c, uint32_t insn);` copre LDM/STM IA/IB/DA/DB con writeback. Esclude il bit PC in LDM, gestito dal chiamante.
  - `static inline void arm_exec_misc(CPUContext* c, uint32_t insn);` copre CLZ, SWP/SWPB, MRS e MSR (solo i campi flag di CPSR, cioè NZCVQ e GE).
- Gli insn vanno passati come costanti, così il compilatore elimina la decodifica.

- [ ] **Step 1: Test con vettori fissi**
  - Ciascuno imposta registri e flag, esegue e controlla il risultato.
  - Prima di scriverli, ogni encoding va controllato disassemblandolo con capstone.

  | Test | Encoding | Istruzione | Input | Atteso |
  |---|---|---|---|---|
  | `adds_overflow` | `0xE0910002` | `adds r0,r1,r2` | r1=0x7FFFFFFF, r2=1 | r0=0x80000000, N=1 Z=0 C=0 V=1 |
  | `subs_borrow` | `0xE0510002` | `subs r0,r1,r2` | r1=0, r2=1 | r0=0xFFFFFFFF, N=1 C=0 V=0 |
  | `movs_lsl_carry` | `0xE1B00081` | `movs r0,r1,lsl #1` | r1=0x80000001 | r0=2, C=1 |
  | `ldr_imm` | `0xE5910004` | `ldr r0,[r1,#4]` | r1=0x08000000, mem[0x08000004]=0xCAFEBABE | r0=0xCAFEBABE |
  | `str_pre_wb` | `0xE5210004` | `str r0,[r1,#-4]!` | — | r1 decrementato di 4 e memoria scritta |
  | `umull` | `0xE0810392` | `umull r0,r1,r2,r3` | r2=r3=0xFFFFFFFF | r0=1, r1=0xFFFFFFFE |
  | `clz` | `0xE16F0F11` | `clz r0,r1` | r1=0x00010000 | r0=15 |

  - Più `cond_table`: tutte e 16 le condizioni su 4 combinazioni NZCV significative.
- [ ] **Step 2: Verificare che falliscano.**
- [ ] **Step 3: Implementare** seguendo l'ARM Architecture Reference Manual (ARMv6). **[LM]** Lo scheletro dello switch sugli opcode e delle tabelle di condizione si può far scrivere in bozza al modello locale.
- [ ] **Step 4: Verificare** — `ctest --preset win-clang`, PASS.
- [ ] **Step 5: Commit** — `git commit -m "cpu: ARM integer instruction semantics"`

### Task 6: Semantiche ARMv6 media, esclusive, CP15 e VFP (`arm_exec.h`, parte 2)

**Files:**
- Modify: `include/fabstyle/arm_exec.h`
- Create: `tests/cpp/arm_v6_vfp_test.cpp`

**Interfaces:**
- Produces:
  - `arm_exec_media(CPUContext*, uint32_t insn)`: parallel add/sub (S/U/Q/UQ/SH/UH × ADD8/SUB8/ADD16/SUB16/ASX/SAX), SEL, SSAT/USAT(16), REV/REV16/REVSH, SXTB/SXTH/UXTB/UXTH/SXTB16/UXTB16 e varianti -A, PKHBT/PKHTB, SMLAD/SMLSD/SMUAD/SMUSD/SMLALD/SMLSLD, SMMUL/SMMLA/SMMLS, USAD8/USADA8, QADD/QSUB/QDADD/QDSUB.
  - `arm_exec_excl(CPUContext*, uint32_t insn)`: LDREX/STREX e le varianti B/H/D, CLREX. Il monitor è a un solo indirizzo (`excl_addr`, `excl_valid`) e STREX ha successo se il monitor è valido sullo stesso indirizzo.
  - `arm_exec_cp15(CPUContext*, uint32_t insn)`:
    - `mrc p15,0,rX,c13,c0,3` legge `tls`;
    - le barriere `mcr p15,0,rX,c7,c10,{4,5}` e `c7,c5,4` non fanno nulla;
    - ogni altro accesso CP15 chiama `fab_unimplemented(insn)`, che stampa un log e interrompe.
  - `arm_exec_vfp(CPUContext*, uint32_t insn, uint32_t pc)`: VLDR/VSTR, VLDM/VSTM/VPUSH/VPOP, VMOV (core↔single, core-pair↔double, immediato, registro), VMRS/VMSR (FPSCR, con `vmrs APSR_nzcv`), VADD/VSUB/VMUL/VNMUL/VDIV/VMLA/VMLS/VNMLA/VNMLS, VABS/VNEG/VSQRT, VCMP/VCMPE (anche con #0), VCVT (f32↔f64, int↔float con arrotondamento, fixed-point).
    - Modalità di arrotondamento da FPSCR.
    - Flush-to-zero se FPSCR.FZ=1.
- I vettori corti VFP (LEN≠0) non sono supportati: `fab_unimplemented`.

- [ ] **Step 1: Test**

  | Test | Encoding | Istruzione | Input | Atteso |
  |---|---|---|---|---|
  | `uadd8_ge` | `0xE6510F92` | `uadd8 r0,r1,r2` | r1=0x80FF0102, r2=0x80010203 | r0=0x00000305, GE=0b1100 |
  | `rev` | `0xE6BF0F31` | `rev r0,r1` | r1=0x11223344 | r0=0x44332211 |
  | `mrc_tls` | `0xEE1D0F70` | `mrc p15,0,r0,c13,c0,3` | tls=0x1FF82000 | r0=0x1FF82000 |
  | `vadd_f32` | `0xEE300A81` | `vadd.f32 s0,s1,s2` | s1=1.5f, s2=2.25f | s0=3.75f |

  - `strex_fail_without_monitor`: STREX senza LDREX precedente scrive 1 nel registro di stato e lascia la memoria invariata.
  - `vcvt_round_to_zero`: `vcvt.s32.f32` di -2.7f dà -2.
  - `vcmp_flags`: `vcmp.f32` seguito da `vmrs APSR_nzcv`; con 1.0 < 2.0 si ottiene N=1, Z=0, C=0, V=0.
- [ ] **Step 2: Verificare che falliscano.**
- [ ] **Step 3: Implementare.** **[LM]** Le tabelle delle parallel add/sub e la decodifica VFP si possono far scrivere in bozza al modello locale.
- [ ] **Step 4: Oracolo differenziale** (opzionale, salta senza unicorn): `tests/tools/test_arm_oracle.py`.
  - Genera 2000 istruzioni casuali, non di controllo, per classe. Le classi sono dataproc, multiply, media, VFP aritmetica; gli encoding sono filtrati con capstone per scartare quelli non definiti.
  - Ognuna viene eseguita su stato casuale, sia in unicorn (`UC_CPU_ARM_1176`) sia nella DLL di test `fabstyle_armtest`.
    - La DLL è un target CMake. Esporta `extern "C" void at_step(CPUContext*, uint32_t insn, uint8_t* scratch, uint32_t scratch_addr)`, che esegue una sola istruzione.
  - Confronta r0–r14, NZCVQ, GE e s0–s31 (bit a bit; per i NaN basta che entrambi siano NaN).
  - Run: `python -m pytest tests/tools/test_arm_oracle.py -q`. Expected: PASS, con 0 discrepanze.
- [ ] **Step 5: Verificare tutti i test e fare commit** — `git commit -m "cpu: ARMv6 media, exclusives, CP15 and VFPv2 semantics"`

### Task 7: Interprete, dispatch e fallback

**Files:**
- Create:
  - `include/fabstyle/dispatch.h` (C11)
  - `src/runtime/interpreter.hpp`, `src/runtime/interpreter.cpp`
  - `src/runtime/dispatch.cpp`
  - `tests/cpp/interpreter_test.cpp`

**Interfaces:**
- Consumes: `arm_exec.h` (Task 5–6), memoria (Task 4).
- Produces (in `dispatch.h`):

```c
typedef void (*GuestFunc)(CPUContext*);
typedef struct { uint32_t addr; GuestFunc fn; } FuncEntry;
extern const FuncEntry g_func_table[]; extern const size_t g_func_count; /* sorted by addr; provided by generated code */
GuestFunc lookup_func(uint32_t addr);               /* binary search, NULL if absent */
void dispatch_indirect(CPUContext* ctx, uint32_t target); /* call semantics: runs target until it returns to ctx->r[14] */
void svc_dispatch(CPUContext* ctx, uint32_t imm, uint32_t pc); /* provided by kernel layer */
void fab_unimplemented(uint32_t insn);
```

- Produces (in `interpreter.hpp`): `void fab::interp_run(CPUContext* ctx, uint32_t pc, uint32_t stop_pc);`
  - interpreta da `pc` finché il PC diventa `stop_pc`;
  - un BL/BLX verso un indirizzo per cui `lookup_func` dà un risultato chiama la funzione nativa;
  - con il bit Thumb impostato chiama `fab_unimplemented` con il messaggio `"thumb at 0x%08X"`.
- `dispatch_indirect`:
  - se l'indirizzo, senza il bit 0, è nella tabella, chiama la funzione;
  - altrimenti logga una volta per indirizzo `INTERP fallback 0x%08X` e chiama `interp_run(ctx, target, ctx->r[14])`.
- Il flusso di controllo dell'interprete copre:
  - B/BL/BLX(imm/reg), BX;
  - dataproc con Rd=PC;
  - LDR in PC;
  - LDM con PC;
  - SVC, che chiama `svc_dispatch(ctx, imm24, pc)`.

- [ ] **Step 1: Test**
  - `interp_loop_sum`: un programma guest di 5 istruzioni a 0x00100000 somma 1..10 in r0 e termina con `bx lr`. Con `stop_pc = lr`, alla fine r0 == 55.
  - `interp_calls_native`: `bl` verso un indirizzo registrato in una `g_func_table` di test, che punta a una funzione C che imposta r0=42. Si aspetta r0 == 42.
  - `dispatch_unknown_target_falls_back_to_interpreter`: `dispatch_indirect` verso un indirizzo non in tabella, a metà di una funzione registrata, esegue tramite interprete e restituisce il risultato corretto.
  - `svc_routed`: SVC 0x28 chiama lo stub di test di `svc_dispatch` con imm == 0x28.
- [ ] **Step 2: Verificare che falliscano.**
- [ ] **Step 3: Implementare.**
- [ ] **Step 4: Verificare** — `ctest --preset win-clang`, PASS.
- [ ] **Step 5: Commit** — `git commit -m "runtime: ARM interpreter, indirect dispatch and fallback"`

### Task 8: Analisi del ricompilatore (disassembly, funzioni, jump table)

**Files:**
- Create:
  - `tools/fabstyle_tools/recomp/__init__.py`
  - `tools/fabstyle_tools/recomp/image.py`
  - `tools/fabstyle_tools/recomp/classify.py`
  - `tools/fabstyle_tools/recomp/discover.py`
  - `tools/fabstyle_tools/recomp/overrides/common.json`
  - `tests/tools/test_discover.py`

**Interfaces:**
- Consumes: `variants.build_variant` (Task 3).
- Produces:
  - `image.Image(code: bytes)`, con i metodi:
    - `word(addr) -> int`
    - `in_text(addr) -> bool`: vero per [0x100000, 0x185000), compreso lo spazio dopo 0x1841FC;
    - `segments`
  - `classify.classify(addr: int, insn: int) -> Insn`, dataclass con i campi:
    - `addr`, `word`, `cond`
    - `kind`: uno tra `"normal"`, `"b"`, `"bl"`, `"blx_imm"`, `"blx_reg"`, `"bx"`, `"ret"`, `"ldr_pc"`, `"ldm_pc"`, `"dp_pc"`, `"svc"`, `"undef"`
    - `target: int|None`, `reads_pc: bool`
  - `discover.discover(img: Image, overrides: dict) -> dict[int, Function]`
    - `Function` ha `start`, `blocks: list[int]`, `insns: dict[int, Insn]`, `jump_tables: dict[int, list[int]]` e `tail_calls: set[int]`.
    - Sorgenti delle partenze:
      - entry 0x100000;
      - target BL/BLX;
      - prologhi `stmdb sp!, {…, lr}` (encoding `0xE92D4xxx`) preceduti da un ritorno o da un letterale;
      - parole in `.rodata` e `.data` che puntano in `.text` e decodificano come istruzione valida;
      - `overrides["extra_starts"]`.
    - Il flusso intra-procedurale si ferma a `ret`, B incondizionato verso un'altra partenza (tail call), `bx rX` con X≠LR e `ldr pc`.
    - Jump table riconosciute:
      - `addls pc, pc, rX, lsl #2` seguito da una tabella di B;
      - `ldrls pc, [pc, rX, lsl #2]` seguito da una tabella di indirizzi, limitata dal `cmp` precedente.
  - CLI `python -I -m fabstyle_tools.recomp.discover <code.bin> <out.json>`.
- Classificazione dei ritorni:
  - `bx lr`, `mov pc, lr`, `pop {…, pc}` (cioè `ldmia sp!` con PC) e `ldr pc, [sp], #4` danno `ret`;
  - le altre LDM o LDR in PC danno `ldm_pc` o `ldr_pc`.

- [ ] **Step 1: Test sintetici** (immagini costruite in memoria con parole ARM)
  - `discovers_bl_target`: 0x100000 contiene `bl 0x100010`, poi `bx lr`; 0x100010 contiene `bx lr`. Si ottengono le funzioni {0x100000, 0x100010}.
  - `jump_table_addls`: sequenza `cmp r0,#2`, `addls pc,pc,r0,lsl #2`, `b default`, tre `b caseN`. Si ottiene `jump_tables` con 3 target.
  - `tail_call_detected`: un `b` incondizionato verso una partenza nota finisce in `tail_calls`.
- [ ] **Step 2: Test d'integrazione** (salta senza ROM)
  - `jp_variant_function_count`: almeno 4000 funzioni, 0x100000 compresa, tutte con `start` in `.text`.
  - `en_variant_discovers_code_cave`: almeno una funzione o un blocco con indirizzo in [0x184200, 0x185000), raggiunto da un `bl`/`b` del codice patchato.
- [ ] **Step 3: Verificare che falliscano.**
- [ ] **Step 4: Implementare.** Capstone (`CS_ARCH_ARM`, `CS_MODE_ARM`) si usa per validare gli encoding e per i commenti; `classify` decodifica i campi da solo sui bit.
- [ ] **Step 5: Verificare** — `python -m pytest tests/tools -q`, PASS.
- [ ] **Step 6: Commit** — `git commit -m "recomp: instruction classification and function discovery"`

### Task 9: Emettitore C e test differenziale ricompilato ↔ interprete

**Files:**
- Create:
  - `tools/fabstyle_tools/recomp/emit.py`
  - `tools/fabstyle_tools/recomp/__main__.py` (CLI `python -I -m fabstyle_tools.recomp <code.bin> <out_dir> [--overrides <json>]`)
  - `tests/tools/test_emit.py`
  - `tests/cpp/recomp_diff_test.cpp`
  - `tests/recomp_fixtures/fixtures.py`: genera un'immagine sintetica con 30 funzioni di test che coprono loop, condizioni, chiamate, jump table, LDM con PC e VFP
- Modify: `CMakeLists.txt`, con un target `recomp_diff_tests` che a build-time genera il C delle fixture e lo compila con il runtime

**Interfaces:**
- Consumes: `discover` (Task 8), `arm_exec.h`, `dispatch.h`.
- Produces: in `out_dir/`:
  - `funcs_NNN.c`, al massimo 500 funzioni ciascuno;
  - `func_table.c`, con `g_func_table` ordinata e `g_func_count`;
  - `funcs.h`, con i prototipi;
  - `manifest.json`, con `code_sha256`, numero di funzioni e lista delle jump table.
- Regole di emissione per istruzione (`label_XXXXXXXX:` solo sui target di salto):
  - **normal**: `if (arm_cond_pass(ctx, C)) arm_exec_<classe>(ctx, 0x<word>u, 0x<addr+8>u);`. Per cond=AL si omette l'`if`.
  - **b interno**: `goto label_X;`.
  - **b verso un'altra funzione o tail call**: `func_X(ctx); return;`.
  - **bl**: `ctx->r[14] = addr+4; func_X(ctx);`. Se il target non è una funzione nota: `dispatch_indirect(ctx, X);`.
  - **blx_reg**: `{ uint32_t t = ctx->r[m]; ctx->r[14] = addr+4; dispatch_indirect(ctx, t); }`.
  - **ret**: si esegue l'eventuale LDM o pop dei registri, poi `return;`.
  - **bx rX con X≠LR, ldr_pc, ldm_pc senza ritorno**: si calcola il target, poi `dispatch_indirect(ctx, t); return;`.
  - **jump table**: `switch` sull'indice, con `goto` sui target.
  - **svc**: `svc_dispatch(ctx, imm, addr);`.
  - **undef**: `fab_unimplemented(word);`.

- [ ] **Step 1: Test**
  - `test_emit.py::splits_500_per_file`: 1201 funzioni finte danno 3 file `funcs_*.c`.
  - `test_emit.py::name_format`: la funzione a 0x100000 si chiama `func_00100000`.
  - `recomp_diff_test.cpp::all_fixtures_match`: per ogni fixture e per 200 stati iniziali casuali (seed fisso 1234), si esegue sia `func_X` sia `interp_run`, con memoria scratch identica. Si confrontano registri, flag, s0–s31 e la memoria scratch.
- [ ] **Step 2: Verificare che falliscano.**
- [ ] **Step 3: Implementare.**
- [ ] **Step 4: Verificare** — `python -m pytest tests/tools -q` e `cmd //c scripts\\build.cmd && ctest --preset win-clang`, PASS.
- [ ] **Step 5: Commit** — `git commit -m "recomp: C emitter and recompiled-vs-interpreter differential test"`

### Task 10: Avvio del gioco fino alla prima syscall (milestone M1)

**Files:**
- Create:
  - `src/runtime/loader.hpp`, `src/runtime/loader.cpp`
  - `src/runtime/svc_trap.cpp`: implementazione provvisoria di `svc_dispatch`, sostituita nel Piano 2
  - `src/platform/main.cpp`
  - `cmake/generate.cmake`
  - `tests/tools/test_boot.py`
- Modify: `CMakeLists.txt`, con i target `fabstyle_jp` e `fabstyle_en`
  - ognuno con una custom command che lancia `variants` e `recomp` in `build/generated/<v>/`;
  - un target viene creato solo se esistono gli asset (ed eventualmente la mod).

**Interfaces:**
- Consumes: tutto quanto sopra.
- Produces:
  - `fab::load_code(const std::vector<uint8_t>& code, const ExHeaderInfo&) -> bool`:
    - mappa e copia text, rodata e data agli indirizzi dei vincoli globali;
    - azzera il BSS subito dopo `.data`;
    - mappa lo stack [0x10000000-0x4000, 0x10000000) e il TLS a 0x1FF82000 (4 KiB);
    - imposta `ctx.r[13]=0x10000000`, `ctx.tls=0x1FF82000`, `ctx.r[15]=0x00100000`.
  - `ExHeaderInfo` si legge da `original_assets/exheader.json`.
  - Il `svc_dispatch` provvisorio stampa `SVC 0x%02X at 0x%08X r0=%08X r1=%08X r2=%08X r3=%08X` e termina con codice 0.
  - `main` accetta `--assets <dir>` (default `original_assets`) e `--trace-calls`, che logga ogni `func_X` invocata tramite il dispatch. Poi chiama `func_00100000(&ctx)`.

- [ ] **Step 1: Test**
  - `test_boot.py::jp_reaches_first_svc` (salta se `build/win-clang/fabstyle_jp.exe` non esiste): l'eseguibile termina con codice 0. Lo stdout contiene una riga che corrisponde a `^SVC 0x[0-9A-F]{2} at 0x00[0-9A-F]{6}` e non contiene `GUEST FAULT` né `unimplemented`.
  - `test_boot.py::en_reaches_first_svc`: stessa cosa per `fabstyle_en.exe`.
- [ ] **Step 2: Verificare che falliscano.**
- [ ] **Step 3: Implementare** e compilare. La build completa del C generato (circa 1,5 MB di ARM) deve finire senza esaurire la memoria.
- [ ] **Step 4: Verificare**
  - `cmd //c scripts\\build.cmd`, poi `python -m pytest tests/tools/test_boot.py -q`: PASS.
  - Run manuale: `build\win-clang\fabstyle_jp.exe --trace-calls`, salvando il log in `build/boot_jp.log`. Riportare all'utente quale SVC arriva per prima e il numero di righe `INTERP fallback`.
  - Ogni fallback va analizzato: se è una funzione mancante, si aggiunge a `overrides/common.json` (`extra_starts`) e si rigenera.
- [ ] **Step 5: Commit e push** — `git commit -m "boot: load code variants and run recompiled code up to first SVC (M1)" && git push`

---

## Self-review (svolta)

- **Copertura dello spec** (§5.1, §5.2, §5.3 per memoria/contesto/dispatch, §5.8 per le varianti `jp`/`en`, §7 per test e tracce): coperta dai Task 2–10. §5.3 kernel e thread, §5.4, §5.5, §5.6, §5.7 e §5.9 sono rimandati ai Piani 2–7, come dichiarato in testa.
- **Coerenza dei tipi**:
  - `CPUContext`, `GuestFunc`, `FuncEntry`, `lookup_func`, `dispatch_indirect` e `svc_dispatch` hanno lo stesso nome e la stessa firma nei Task 4, 7, 9 e 10;
  - `build_variant` è usato nei Task 3, 8 e 10;
  - `interp_run(ctx, pc, stop_pc)` è usato nei Task 7 e 9.
- **Review Focus**: ognuna delle 5 voci ha un test nominato nel task che possiede il codice.
