# FabStyle (CTR-P-AFVJ) — Porting nativo per PC: design

Data: 2026-12-10 · Stato: bozza da approvare

## 1. Intento e perché

Portare FabStyle (3DS, Giappone) su desktop come eseguibile nativo, partendo dalla
copia della ROM dell'utente. Motivazioni dell'utente:

- **Conservazione**: il gioco deve girare su PC moderni senza dipendere da un emulatore.
- **Traduzione in inglese**: usare la patch inglese esistente (distribuita online).
- **Risoluzione più alta** rispetto all'emulazione.
- **Stabilità**: con la patch inglese, negli emulatori il gioco si blocca dopo le
  cutscene. Il porting deve permettere di individuare e correggere il problema.

Piattaforma iniziale: Windows x64. Linux e macOS sono rimandati, ma il codice non deve
precluderli.

Il progetto sarà rilasciato con la **licenza più libera possibile**. Proposta: MIT, che
è compatibile con tutte le dipendenze previste (SDL2 zlib, Capstone BSD, Teakra MIT,
glad MIT). Il codice sorgente è su GitHub, `gomualbe/restyle-3d`, per ora privato.

## 2. Obiettivi, non-obiettivi, anti-obiettivi

**Obiettivi**
- Eseguibile Windows che avvia il gioco e lo rende giocabile dall'inizio alla fine:
  menu, gameplay, cutscene 3D (Event3D), filmati `.moflex`, audio, salvataggi.
- Rendering a risoluzione interna scalabile (1×–4× o più) dei due schermi.
- Caricamento di file sostitutivi sopra la RomFS (stile LayeredFS), così la patch
  inglese si applica senza toccare la ROM.
- Input da tastiera/gamepad (SDL), con il touch dello schermo inferiore fatto via mouse.
- Strumenti di diagnosi (tracce di syscall/IPC, dump dei comandi GPU, traccia delle
  chiamate) che permettano di analizzare il blocco post-cutscene.

**Non-obiettivi (per ora)**
- Linux e macOS (resta solo la portabilità del codice).
- Funzioni online e di rete: StreetPass (`cecd`), SpotPass (`boss`), `frd`, `http`,
  `ssl`, `soc`, multiplayer locale (`nwm::UDS`, `dlp`), `news`. Restano stub che
  rispondono "non disponibile".
- 3D stereoscopico: si renderizza solo l'occhio sinistro.
- Fotocamera, microfono e infrarossi: stub (si verifica in fase di sviluppo se il gioco
  li richiede davvero).
- Un emulatore 3DS generico: si implementa solo ciò che serve a questo titolo.

**Anti-obiettivi (anche se funzionasse, sarebbe un fallimento)**
- Includere, adattare o consultare come riferimento implementativo codice GPL (Citra,
  Azahar). Il motivo è la licenza: il progetto deve restare rilasciabile con una licenza
  permissiva. Regole:
  - **consentito**: specifiche pubbliche (3dbrew, specifiche ARM, documentazione PICA200);
  - **consentito**: librerie con licenza permissiva (MIT/BSD/zlib);
  - **consentito**: usare Azahar come **oracolo a scatola chiusa**, cioè eseguirlo e
    confrontarne le uscite (immagini, tracce, dump) con le nostre;
  - **non consentito**: aprire il sorgente GPL.
- Includere nel repository o distribuire dati del gioco: ROM, asset estratti, codice
  generato dalla ROM.
- Modificare `original_assets/` dopo l'estrazione.

## 3. Cosa sappiamo del titolo (analisi del 2026-12-10)

- NCSD da 2 GiB (circa 1 GiB di contenuto reale), NCCH **non cifrato**, product code
  CTR-P-AFVJ, title ID 0004000000071D00.
- `.code` compresso (BLZ). Decompresso pesa 0x1C9000 byte:
  - `.text` 0x00100000, 0x1841FC byte
  - `.rodata` 0x00285000, 0x3434C byte
  - `.data` 0x002BA000, 0xEB04 byte, più 0x2FEE4 di BSS
  - stack 0x4000
- Codice quasi tutto **ARM** (circa 85% di istruzioni con condizione AL, Thumb trascurabile)
  e con molto VFP. Circa 4.400 prologhi `push` e circa 24.000 `bl`. Nessun modulo CRO.
- Syscall usate: 0x32 SendSyncRequest (94 punti), 0x22 ArbitrateAddress (88),
  0x23 CloseHandle (66), 0x28 GetSystemTick (28), 0x14 ReleaseMutex (21), 0x18/0x19
  eventi, 0x08 CreateThread, 0x0A SleepThread, 0x01 ControlMemory, 0x1F MapMemoryBlock,
  0x2D ConnectToPort, 0x3C Break e altre singole.
- Motore **KTGL** di Koei Tecmo. Layout con `nw::lyt` (NintendoWare). La grafica passa
  dall'API DMP/GD del SDK, che produce liste di comandi PICA200; nelle stringhe del
  codice compaiono texture procedurali (`ptSampler*`) e shadow texture
  (`shadowZScale`).
- Servizi dichiarati: APT:U, fs:USER, gsp::Gpu, gsp::Lcd, hid:USER, dsp::DSP, y2r:u,
  cfg:u, ptm:u, ac:u, ndm:u, mic:u, cam:u, ir:USER, ldr:ro e quelli di rete sopra.
- RomFS: 3.436 file.

  | Formato | File | Peso | Contenuto |
  |---|---|---|---|
  | `.bcstm` | 2.518 | 391 MB | audio |
  | `.moflex` | 21 | 384 MB | video |
  | `.g1t` | 161 | — | texture Koei Tecmo |
  | `.g1m` | 67 | — | modelli Koei Tecmo |
  | `.g1a` | 142 | — | animazioni Koei Tecmo |
  | `.arc` | 144 | 65 MB | archivi |
  | `.bin` | 37 | 100 MB | dati vari |
  | `.bcsar` | 1 | — | archivio audio |
  | script `.eve/.evc` | 85 + 85 | — | eventi |
  | `Msg/*.dat` | 147 | — | testi |
  | `.shbin` | 6 | — | shader |

  Il codice accede ai file come `rom:/...`. Il salvataggio è `data:/hama_save.bin`.
- Toolchain disponibile:
  - MSVC 14.44 e clang-cl (VS 2022 in `F:\`);
  - CMake e Ninja (installati con winget il 2026-12-10);
  - Python 3.10 e Java 21;
  - Ghidra 12.2 in `%USERPROFILE%\tools`;
  - Node 24.22.3, che serve a REA.
- **Chi usa la pipeline** (decisione del costruttore): per ora solo l'utente. Deve però
  restare riproducibile da chiunque abbia la propria ROM, con build da un solo comando e
  senza mai distribuire codice generato.

## 4. Approcci considerati

| Approccio | Pro | Contro |
|---|---|---|
| **A. Ricompilazione statica + runtime scritto da zero** (con librerie permissive dove esistono) | Controllo totale, codice compreso fino in fondo, licenza libera | Il renderer PICA200 è il grosso del lavoro e allunga i tempi |
| B. Ricompilazione + moduli GPU/audio di Azahar | Arrivo rapido, upscaling già pronto | Progetto vincolato alla GPLv2, dipendenza corposa |
| C. Azahar impacchettato come player del solo gioco | Il più rapido | È un'emulazione: non dà i benefici cercati e probabilmente il blocco resta |

**Scelta dell'utente: A.** Il motivo è la licenza permissiva. L'utente ha lasciato al
costruttore la libertà di mescolare le strade se conviene. Decisione: si resta su A
senza alcun codice GPL. Si usano però componenti permissivi che evitano lavoro
"alla cieca", in particolare Teakra (MIT) per l'audio (vedi 5.6). B resta esclusa
perché imporrebbe la GPLv2 all'intero progetto.

## 5. Architettura

```
ROM (.3ds dell'utente)
  └─ tools/extract    → original_assets/  (exefs/code.bin decompresso, exheader.json, romfs/)
       └─ tools/recomp → build/generated/*.c  (funzioni func_XXXXXXXX + tabella di dispatch)
            └─ eseguibile = generated + runtime + hle + gpu + audio + platform
```

### 5.1 Estrazione (`tools/extract`, Python)
- Legge NCSD → NCCH → ExHeader / ExeFS / RomFS (IVFC livello 3). Decomprime `.code`.
- Scrive `original_assets/exefs/code.bin`, `original_assets/exheader.json` (segmenti,
  stack, servizi, title ID) e `original_assets/romfs/…`. L'operazione è idempotente e,
  una volta estratti, i file non vengono più modificati.
- Controlla il product code e lo SHA-256 del `code.bin` atteso, così una ROM diversa
  viene riconosciuta e segnalata.

### 5.2 Ricompilatore (`tools/recomp`)
- Input: `code.bin` e il layout dei segmenti. Input facoltativo: un `code.bin`
  alternativo (per esempio patchato).
- **Individuazione delle funzioni**, combinando:
  - entry point e target dei `bl`/`blx`;
  - prologhi `push {…, lr}`;
  - scansione di `.rodata` e `.data` alla ricerca di puntatori nel range di `.text`
    (vtable e callback);
  - riconoscimento delle jump table (`ldr pc, [pc, rX, lsl #2]`, `addls pc, pc, …`);
  - file di override scritti a mano per i casi difficili.
- **Output**: una funzione C11 per ogni funzione guest, `void func_XXXXXXXX(CPUContext*)`.
  - I salti interni diventano `goto` su label.
  - Le istruzioni condizionali diventano `if`.
  - NZCV è tenuto in campi separati del contesto.
  - Al massimo 500 funzioni per file.
- **Insieme di istruzioni**: ARMv6K completo per quanto usato dal gioco.
  - dati e moltiplicazioni, comprese `umull`/`smlal`;
  - load/store, anche multipli;
  - istruzioni media ARMv6 (`uadd8`, `sel`, `ssat`, `rev`, …);
  - `ldrex`/`strex`/`clrex`;
  - `mrc p15, 0, rX, c13, c0, 3` (puntatore TLS);
  - VFPv2 in singola e doppia precisione, con FPSCR;
  - Thumb-1 solo se serve.
- **Chiamate**:
  - `bl` diventa una chiamata C diretta;
  - `bx`/`blx reg`, `ldr pc` e `pop {pc}` verso target non noti passano da
    `dispatch_indirect`;
  - i ritorni (`bx lr`, `pop {…, pc}`) diventano `return` quando il target coincide con
    l'LR atteso, altrimenti passano dal dispatch.
- **Fallback**: un indirizzo non ricompilato va a un **interprete ARM** nel runtime, che
  lo segnala nel log; così si scopre e si aggiunge la funzione mancante.

### 5.3 Runtime (`src/runtime`, C++17)
- **Memoria**: si riservano 4 GiB host (VirtualAlloc reserve) come `g_mem_base`, con le
  regioni guest committate su richiesta:
  - codice/dati a 0x00100000;
  - heap a 0x08000000;
  - linear heap FCRAM, mappata sia virtuale (0x14000000) sia fisica (0x20000000) per la
    GPU;
  - VRAM a 0x1F000000;
  - config memory e shared page a 0x1FF80000/0x1FF81000;
  - TLS a 0x1FF82000;
  - blocchi di memoria condivisa (HID, GSP, DSP).

  Accessi solo tramite le macro `MEM_*` definite in `AGENT.md`.
- **CPU context** come in `AGENT.md`, con in più NZCV, Q, GE e FPSCR.
- **Thread**: ogni thread guest è un thread host. Un lock globale fa sì che giri un solo
  thread guest alla volta, e il cambio avviene alle syscall bloccanti, con le priorità
  rispettate. Questo ricalca lo scheduler del core applicativo del 3DS ed evita data race
  nel codice del gioco.
- **Kernel HLE** (`svc.cpp`):
  - tabella degli handle e oggetti: event, mutex, semaphore, timer, address arbiter,
    thread, shared memory, port e session;
  - WaitSynchronization1/N con timeout;
  - GetSystemTick a 268.111.856 Hz, derivato dal clock host;
  - Break e OutputDebugString finiscono nel log.
- **IPC**: SendSyncRequest legge il command buffer dal TLS (+0x80) e lo passa al servizio
  collegato alla sessione. I servizi sono implementati al livello dei comandi IPC, non
  delle funzioni `nn::` del SDK.

### 5.4 Servizi HLE (`src/hle`)
- **srv:**: registrazione e porte.
- **APT:U**: init, ciclo di vita dell'applet, notifiche; nessun applet di sistema reale.
- **fs:USER**:
  - archivio RomFS servito da `original_assets/romfs`, con sopra la cartella di override
    `mods/romfs/`;
  - SaveData ed ExtSaveData su una cartella host;
  - SDMC finto se richiesto.
- **hid:USER**: memoria condivisa con pad, touch, circle pad, accelerometro e giroscopio
  (questi due fermi), aggiornata da SDL a 234 Hz equivalenti.
- **gsp::Gpu / gsp::Lcd**:
  - memoria condivisa con la coda dei comandi GX (RequestDma, ProcessCommandList,
    MemoryFill, DisplayTransfer, TextureCopy, FlushCache);
  - interrupt PSC0/PSC1/VBlank0/VBlank1/PPF/P3D;
  - framebuffer info;
  - VBlank a 59,83 Hz.
- **dsp::DSP**: HLE della pipeline audio (vedi 5.6).
- **y2r:u**: conversione YUV → RGB fatta in software, con eventi di completamento
  corretti. È il primo sospettato del blocco post-cutscene.
- **cfg:u**: modello, regione JPN, lingua di sistema e nome utente configurabili.
- **ptm/ac/ndm/mic/cam/ir/ldr:ro** e servizi di rete: stub che restituiscono "non
  disponibile" o codici di errore plausibili.

### 5.5 GPU PICA200 (`src/gpu`, OpenGL 3.3 core)
- Esecuzione delle command list: decodifica dei registri PICA, draw indicizzati e non
  indicizzati, vertex loader con attributi e buffer di vertici.
- **Vertex shader** (bytecode PICA da `.shbin` e dai caricamenti fatti dal gioco):
  - prima un interprete CPU, semplice e verificabile;
  - poi la traduzione in GLSL per le prestazioni;
  - geometry shader solo se il gioco li usa.
- **Pipeline fragment** tradotta in GLSL generato e messo in cache per configurazione:
  - 6 stadi TEV con buffer;
  - fragment lighting con LUT;
  - fog;
  - texture procedurali;
  - shadow;
  - alpha/stencil/depth test, blending e logic op.
- **Texture**: decoder per tutti i formati PICA (RGBA8, RGB8, RGB5A1, RGB565, RGBA4, IA8,
  HILO8, I8, A8, IA4, I4, A4, ETC1, ETC1A4) con swizzle Morton. Cache per indirizzo e
  hash, invalidata da scritture della CPU o da DMA.
- **Surface cache e upscaling**: i color e depth buffer in VRAM o FCRAM diventano FBO a
  N× la risoluzione nativa. DisplayTransfer e TextureCopy operano tra superfici. Quando la
  CPU legge una regione, la superficie viene riscritta in memoria guest a 1×.
- **Presentazione**: top 400×240 e bottom 320×240, ruotati come sul 3DS, in una finestra
  SDL con layout configurabile (impilati, affiancati, solo superiore con l'inferiore a
  comparsa). Il mouse sullo schermo inferiore genera il touch.

### 5.6 Audio (`src/audio`)
- Il firmware DSP è **incluso nel codice del gioco**: magic `DSP1` a VA 0x2BCAEC, inizio
  del firmware a 0x2BC9EC, circa 0xBD60 byte in `.data`. Il gioco lo carica con
  `dsp::DSP` LoadComponent.
- Soluzione scelta: **LLE con Teakra** (emulatore del DSP Teak, licenza MIT, come
  dipendenza esterna). Il servizio `dsp::DSP` diventa un ponte tra il gioco e Teakra:
  - caricamento del firmware;
  - semafori e interrupt;
  - pipe;
  - accesso DMA alla FCRAM tramite AHBM.

  L'audio risulta fedele senza dover reimplementare il firmware e senza codice GPL.
- **Rischio prestazioni**: Teakra va eseguito su un thread dedicato, sincronizzato a
  blocchi di campioni. Se non regge il tempo reale, si scriverà un HLE dell'interfaccia
  del firmware usando Teakra come oracolo per il confronto.
- Output a 32.728 Hz convertito alla frequenza del device SDL.

### 5.7 Video `.moflex`
- La decodifica Mobiclip sembra fatta dal codice del gioco (va verificato all'inizio),
  quindi gira già ricompilata. Al porting serve solo `y2r:u` corretto e la presentazione.
- Se invece la decodifica fosse demandata a hardware o servizi, se ne deciderà la
  soluzione in quel momento.

### 5.8 Traduzione inglese
Patch di riferimento: **FabStyle-English-v0.9.5-beta** (copia locale in `patch/`,
ignorata da git), formato Citra/Luma `0004000000071D00/{romfs/, exefs/code.ips}`.

- **romfs/**: 379 MB circa di file sostitutivi.
  - testi: tutti i 147 `Msg/*.dat`;
  - video sottotitolati: tutti i 21 `Movie/*.moflex`;
  - `Event3D`, `GameData`, texture UI e altri.
- **exefs/code.ips**: IPS con 335 record, circa 9,7 KB in totale.
  - 137 record nel `.text`, circa 3,9 KB;
  - 170 in `.rodata`, circa 5,5 KB;
  - 28 in `.data`;
  - un blocco di **2.453 byte a 0x184200**, cioè **codice nuovo** messo nello spazio
    libero tra la fine del `.text` (0x1841FC) e l'inizio della `.rodata` (0x185000).

Conseguenze per il design:

- Il ricompilatore applica l'IPS in memoria prima dell'analisi. Si producono **due
  build**: `jp` (codice originale) ed `en` (codice patchato).
  - l'individuazione delle funzioni deve coprire il blocco a 0x184200;
  - gli override manuali e gli hook del runtime sono legati allo SHA-256 del codice
    effettivo.
- Il runtime cerca le mod in `mods/0004000000071D00/romfs/`, con lo stesso layout di
  Citra, così l'utente copia la cartella della patch così com'è.
  - La build `en` richiede anche `exefs/code.ips`, verificato tramite hash.
- **Blocco post-cutscene**: le modifiche al codice (hook nel `.text`, codice aggiunto) e
  i video ri-codificati sono sospettati quanto `y2r`. La diagnosi parte dal confronto
  `jp`/`en` sullo stesso punto del gioco.
- **Dove può stare la correzione** (decisione del costruttore): ovunque serva.
  - nel runtime o nei servizi;
  - tramite sostituzione o hook di una funzione guest, legata all'hash del codice;
  - in casi estremi, con file corretti distribuiti come overlay separato. Questi
    richiedono l'accordo dell'autore della patch, dato che è un'opera di terzi.

### 5.9 Piattaforma (`src/platform`)
- SDL2: finestra, contesto GL (con glad), input, audio, gamepad.
- Configurazione in un file `.ini` accanto all'eseguibile: scala, layout, mappatura
  tasti, lingua cfg, percorsi.
- Unico punto con codice specifico Windows, per non precludere Linux e macOS.

## 6. Struttura del progetto

```
restyle-3d/
  AGENT.md                istruzioni per agenti (aggiornato: niente Thumb-2, HLE a livello IPC)
  CMakeLists.txt
  cmake/                  toolchain, dipendenze (SDL2, glad via FetchContent)
  docs/                   design, piani, note di reverse engineering
  include/                header condivisi (mem.h, cpu_context.h, dispatch.h)
  tools/extract/          estrattore ROM (Python)
  tools/recomp/           ricompilatore (Python + Capstone come decoder ARM)
  src/runtime/            memoria, contesto, dispatch, interprete ARM, kernel, thread
  src/hle/                servizi (srv, apt, fs, hid, gsp, dsp, y2r, cfg, stub)
  src/gpu/                PICA200 → OpenGL
  src/audio/              DSP HLE e mixer
  src/platform/           SDL, configurazione, main
  tests/                  unit test e test differenziali
  original_assets/        (generato dall'utente, ignorato da git)
  build/                  (generato: build/generated/{jp,en}/*.c, binari)
  mods/                   (patch dell'utente, ignorato da git)
  patch/                  (copia locale della patch inglese, ignorata da git)
  third_party/            (dipendenze permissive scaricate da CMake: SDL2, glad, Teakra)
```

`src/recompiled/` viene eliminata: il codice generato deriva dalla ROM e sta solo in
`build/`.

## 7. Verifica e diagnosi
- **Test differenziali CPU**: per un campione di funzioni e di istruzioni sintetiche si
  confrontano gli stati finali dell'interprete ARM e del codice ricompilato.
- **Unit test**: decoder delle texture e confronto dei formati, BLZ, parser RomFS,
  servizi IPC (command buffer in ingresso e in uscita).
- **Tracce attivabili**: syscall, IPC per servizio e comando, dispatch indiretti non
  risolti, command list GPU (dump su file), stack di chiamate guest.
- **Milestone visive**: screenshot del titolo, di un menu e di una cutscene.

## 8. Milestone
1. **M0 — Tooling**: CMake, Ninja e SDL2 pronti; estrattore; repository git con
   `.gitignore` per ROM, asset e generati.
2. **M1 — CPU**: ricompilatore e interprete; il gioco esegue fino alla prima syscall con
   log delle chiamate.
3. **M2 — Kernel e servizi di base**: srv, APT, fs, cfg, hid e thread; il gioco arriva al
   suo ciclo principale, con il frame loop in attesa di VBlank.
4. **M3 — GPU 1×**: il titolo e i menu `nw::lyt` sono visibili e corretti.
5. **M4 — Input e gameplay**: touch e pulsanti, salvataggio e caricamento.
6. **M5 — Audio**: musica ed effetti.
7. **M6 — Cutscene**: Event3D e filmati `.moflex` con y2r; analisi e correzione del
   blocco post-cutscene, con la patch inglese applicata.
8. **M7 — Upscaling e rifinitura**: scala N×, layout, configurazione, prestazioni.

## 9. Decisioni lasciate al costruttore
- Strategia dei flag (eager o lazy) e ottimizzazioni del C generato.
- Uso di Capstone o di un decoder proprio dentro il ricompilatore.
- Formato dei log e del dump GPU.
- Licenza finale: MIT è la proposta. 0BSD o Unlicense sono alternative ancora più libere,
  se l'utente le preferisce.
- Allocazione dei compiti al modello locale (LM Studio, `qwen4-35b-a3b`, contesto 16k):
  pezzi isolati come decoder delle texture, tabelle di istruzioni e stub dei servizi,
  sempre revisionati e testati prima di essere integrati.
