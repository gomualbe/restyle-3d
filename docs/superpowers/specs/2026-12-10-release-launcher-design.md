# FabStyle PC — Release desktop, launcher, input e impostazioni (addendum al design)

Data: 2026-12-10. Integra `2026-12-10-fabstyle-pc-port-design.md` (resta l'autorità per CPU, kernel, GPU, audio). Dove questo documento cambia una scelta di quello (SDL2 → SDL3, toolchain), lo dice esplicitamente.

## 1. Intento

Chi scarica la release da GitHub deve ottenere un solo zip che contiene **tutto il necessario** per trasformare il proprio dump di FabStyle in un gioco nativo per PC, senza installare strumenti di sviluppo e con il minimo di passaggi su internet. Il gioco si usa con tastiera/mouse o controller (PS5 e stile Xbox) e ha un menu impostazioni in-game (controlli, risoluzione, opzioni principali). La struttura deve permettere in seguito release per Linux e macOS.

## 2. Obiettivi, non-obiettivi, anti-obiettivi

**Obiettivi**
- Zip per Windows x86-64 con: launcher, runtime, compilatore, Python per gli strumenti, licenze di terze parti, README.
- Primo avvio guidato: scelta del `.3ds`/`.cci`/`.cia` decriptato, patch inglese, compilazione locale con barra di avanzamento, avvio.
- Input: tastiera + mouse; controller Xbox/XInput, DualSense, DualShock 4, e altri via database SDL; rimappatura.
- Impostazioni in-game in overlay, salvate su file.
- Crediti visibili all'autore della patch inglese.
- Pipeline di release riproducibile (GitHub Actions) già predisposta per Linux e macOS.

**Non-obiettivi (per ora)**
- Release giocabile: finché kernel/servizi e GPU non esistono, la release è una *anteprima tecnica* (pre-release) che arriva fino al punto raggiunto dal runtime.
- Build Linux/macOS effettive (solo predisposte).
- Firma del codice/notarizzazione.

**Anti-obiettivi**
- Nessun dato del gioco nello zip o nel repository: né codice ricompilato, né asset, né file della patch.
- Nessuna dipendenza GPL.
- Nessun accesso a internet senza consenso esplicito; l'unico download è la patch, dall'URL ufficiale dell'autore.
- Nessuna impostazione finta: una voce che non ha ancora effetto è nascosta o disabilitata con il motivo.

## 3. Approcci considerati

**Come il `.3ds` diventa gioco nativo sul PC dell'utente**
- **A — compilatore incluso (scelto dall'utente).** Il pacchetto contiene LLVM; al primo avvio il gioco viene ricompilato localmente (alcuni minuti, una volta). Velocità piena. Costo: zip di qualche centinaio di MB.
- B — solo interprete. Zip leggero, avvio immediato, ma è un emulatore lento: contrario allo scopo del port. Scartato.

**Patch inglese**
- Il repository della patch (`github.com/No-Check9467/FabStyle-English`) non ha licenza e il README dice "Solo fan project": senza permesso non la possiamo ridistribuire. Inoltre la patch contiene file del gioco modificati (testi, layout, video ricodificati, 379 MB): ridistribuirli esporrebbe il repository a rimozione DMCA.
- **b — download dal launcher (scelto).** Il launcher, con consenso, scarica dalla release ufficiale `v0.9.5-beta` l'asset `FabStyle-English-v0.9.5-beta-Emulator-Citra-Azahar-ManicEMU.zip` (338 MB) e lo verifica.
- c — l'utente indica uno zip o una cartella della patch già scaricati (sempre disponibile, anche offline).
- a — inclusione nel pacchetto solo con permesso scritto dell'autore e solo per le parti create da lui; resta aperto, fuori da questo lavoro.

**Toolchain inclusa**
- **llvm-mingw (scelto):** clang + lld + intestazioni e CRT mingw-w64, autosufficiente, licenze Apache-2.0 con eccezione LLVM / ZPL / pubblico dominio: ridistribuibile.
- clang-cl: richiede le librerie dell'SDK Windows e del runtime MSVC, che non si possono ridistribuire. Scartato per la release (resta per lo sviluppo, finché entrambi compilano).

**Libreria piattaforma: SDL3 invece di SDL2 (cambia il design principale §5.9).** SDL3 (zlib) è stabile, ha API gamepad migliori (DualSense, prompt, sensori), finestre di dialogo native per aprire file, ed è la base per Linux/macOS.

**UI: Dear ImGui (MIT)** per launcher e overlay, disegnata con il renderer SDL3 (nel launcher) e sopra il frame del gioco (nel runtime).

## 4. Architettura

### 4.1 Contenuto dello zip
```
FabStyle-<versione>-windows-x64/
  FabStyle.exe            launcher (SDL3 + ImGui): primo avvio, aggiornamento cache, avvio gioco
  README.txt              istruzioni utente, crediti, note legali
  LICENSE.txt             MIT del progetto
  THIRD_PARTY_NOTICES.txt licenze di tutto ciò che è incluso
  sdk/                    tutto ciò che serve per compilare e collegare il gioco
    include/fabstyle/     header del runtime usati dal codice generato
    lib/                  libreria statica del runtime + SDL3 + ImGui (compilate con llvm-mingw)
  toolchain/              llvm-mingw (solo le parti necessarie: clang, lld, sysroot x86_64)
  python/                 CPython embeddable + fabstyle_tools + capstone
```
Nessun file del gioco o della patch.

### 4.2 Cartella dati dell'utente
- Predefinita: `%APPDATA%\FabStyle\` (Linux `$XDG_DATA_HOME/fabstyle`, macOS `~/Library/Application Support/FabStyle`).
- Modalità portabile: se accanto all'eseguibile esiste `portable.txt`, tutto va in `./data/`.
- Contenuto: `assets/` (estrazione del dump, come `original_assets/` oggi), `mods/0004000000071D00/` (patch), `cache/<variante>/` (C generato, oggetti, eseguibile del gioco, manifest), `config.ini`, `saves/`, `logs/`.

### 4.3 Flusso del launcher
1. Se mancano gli asset estratti: schermata "Seleziona il tuo FabStyle (Giappone)" con finestra di dialogo SDL3. Verifica product code `CTR-P-AFVJ` e SHA-256 del code.bin (estrattore esistente). Messaggi chiari per dump criptato, regione sbagliata, file non valido.
2. Patch inglese, tre scelte: **Scarica dall'autore** (mostra autore, link, dimensione, chiede consenso), **Ho già lo zip o la cartella**, **Gioca in giapponese**. Download: WinHTTP su Windows (API di sistema), libcurl su Linux/macOS, dietro un'interfaccia `platform_download`. Estrazione zip: miniz (MIT). Verifica: SHA-256 di `exefs/code.ips` = `b5802567767d73b250b63d65c19298e05ca2622b160e818f33a6437652c728c1` (valore già fissato dal progetto); se diverso, la patch non viene usata e l'utente vede il motivo.
3. Compilazione: per la variante scelta (en se la patch è valida, altrimenti jp) il launcher esegue con il Python incluso `variants` → `recomp`, poi compila i `.c` in parallelo con il clang incluso (un processo per core) e collega `FabStyleGame.exe` contro `sdk/lib`. Barra di avanzamento per fase, log in `logs/build.log`, annullabile.
4. Cache: la chiave è SHA-256 del code della variante + versione runtime/SDK + versione toolchain. Se coincide, si salta la compilazione. Pulsante "Ricompila" nelle impostazioni.
5. Avvio di `FabStyleGame.exe` con il percorso dati; il launcher resta come schermata iniziale (Gioca / Impostazioni / Informazioni / Esci).

Scelta: il gioco è un **eseguibile collegato sul PC dell'utente** (runtime statico + codice generato), non una DLL caricata dal launcher. Evita l'esportazione di simboli tra exe e DLL ed è identico su Linux/macOS.

### 4.4 Input
- Dispositivi: tastiera, mouse, gamepad SDL3 (XInput/Xbox, DualSense, DualShock 4, Switch Pro, generici). Hot-plug.
- Pulsanti 3DS: A, B, X, Y, L, R, Start, Select, croce direzionale, Circle Pad (analogico), touch screen inferiore. (ZL/ZR/C-Stick non servono a FabStyle.)
- Touch: con il mouse, clic sullo schermo inferiore. Con il controller, lo stick destro muove un cursore sullo schermo inferiore e un pulsante (predefinito R3, rimappabile) tocca; in alternativa il touchpad del DualSense.
- Layout dei pulsanti frontali: "posizionale" (predefinito, come la posizione fisica del 3DS) o "per nome" (A Xbox = A 3DS). Icone dei prompt secondo il controller collegato (Xbox / PlayStation).
- Mappature salvate per tipo di dispositivo in `config.ini`; zona morta e velocità del cursore regolabili.
- Combinazione per aprire il menu: Esc / F1 da tastiera; pulsante Guide/PS, oppure Select+Start tenuti 1 s.

### 4.5 Impostazioni in-game (overlay)
Overlay ImGui disegnato sopra il gioco; mentre è aperto il gioco è in pausa e l'input va solo al menu (navigabile anche col controller).
- **Video:** risoluzione interna (1×–8× della nativa 400×240/320×240), modalità finestra/schermo intero senza bordi/schermo intero, dimensione finestra, VSync, disposizione schermi (verticale, affiancati, grande + piccolo, solo superiore con inferiore richiamabile), filtro (nearest / lineare).
- **Controlli:** rimappatura per tastiera e controller, test input dal vivo, layout posizionale/per nome, zona morta, velocità cursore, ripristina predefiniti.
- **Audio:** volume generale, musica, voci, effetti (attivo quando esiste l'audio, Plan audio).
- **Lingua/gioco:** inglese/giapponese (cambia variante: richiede ricompilazione o la seconda variante in cache, e riavvio).
- **Sistema:** cartella dati, apri log, ricompila, informazioni e crediti.
Le voci senza effetto finché il sottosistema non esiste (es. risoluzione interna prima della GPU) sono disabilitate con la nota "disponibile quando il rendering sarà implementato".

### 4.6 Struttura multipiattaforma
Interfacce con implementazione per sistema:
- `platform_paths` (cartella dati, portabile), `platform_download`, `platform_process` (avvio compilatore/gioco, cattura output), `platform_toolchain` (Windows: llvm-mingw incluso; Linux: LLVM incluso o `cc` di sistema; macOS: clang di Xcode Command Line Tools o LLVM incluso), gestore fault (oggi SEH; segnali su POSIX), riserva memoria (oggi VirtualAlloc; mmap su POSIX).
- `arm_fpenv_sync`: oggi x86-64 (MXCSR); macOS arm64 richiederà la variante FPCR (resta `#error` finché non serve).
- Il CMake ha preset per `windows-mingw-release`, e preset predisposti (non costruiti) per `linux-x64` e `macos-arm64`/`macos-x64`.

### 4.7 Pipeline di release
- GitHub Actions al push di un tag `v*`: runner Windows, scarica versioni fissate (con SHA-256) di llvm-mingw, CPython embeddable, wheel di capstone, sorgenti SDL3 e Dear ImGui; compila sdk e launcher con llvm-mingw; esegue i test che non richiedono il gioco; assembla lo zip; genera `THIRD_PARTY_NOTICES.txt`; pubblica la release (pre-release finché non è giocabile). Job Linux/macOS presenti ma disattivati.
- Un controllo nella pipeline fallisce se nello zip compare un file con estensione o firma da dati del gioco (`.3ds`, `.cci`, `.cia`, `code.bin`, NCCH, romfs) o della patch.
- La build di sviluppo locale (clang-cl) resta; il codice deve compilare con entrambe le toolchain.

### 4.8 README della release e crediti
README.txt (inglese, con breve sezione italiana) e note della release GitHub:
- cosa serve: il proprio dump giapponese **decriptato** (CTR-P-AFVJ, `.3ds`/`.cci`/`.cia`), lo spazio libero misurato in R2 (dump estratto + patch + cache di compilazione), Windows 10/11 x64;
- primo avvio passo per passo, tempi attesi, dove finiscono i dati;
- controlli predefiniti (tastiera e controller) e come aprire le impostazioni;
- **Crediti:** traduzione inglese di **No-Check9467** — `https://github.com/No-Check9467/FabStyle-English` — scaricata dal launcher dalla sua release ufficiale, non inclusa nel pacchetto; progetto e runtime (MIT); componenti di terze parti (rimando a THIRD_PARTY_NOTICES);
- nota legale: nessun dato di gioco incluso, FabStyle © dei rispettivi proprietari, progetto non affiliato;
- risoluzione problemi (dump criptato, antivirus che blocca il compilatore, spazio disco, log da allegare alle segnalazioni).
I crediti compaiono anche nella schermata "Informazioni" del launcher e nella schermata di scelta della patch.

## 5. Tappe
- **R0 — Fondamenta piattaforma:** build con llvm-mingw, SDL3 + ImGui nel runtime, finestra del gioco con area schermi (placeholder finché non c'è la GPU), input e overlay impostazioni funzionanti con `config.ini`.
- **R1 — Launcher e compilazione locale:** primo avvio completo (import dump, patch b/c, compilazione con toolchain inclusa, cache, avvio), cartella dati/portabile.
- **R2 — Pacchetto e pipeline:** zip, THIRD_PARTY_NOTICES, README, controllo anti-dati-di-gioco, GitHub Actions, pre-release "anteprima tecnica".
I piani successivi del design principale (kernel/servizi, GPU, audio, cutscene, upscaling) attivano via via le voci delle impostazioni e rendono la release giocabile.

## 6. Lasciato al costruttore
Scelte interne di implementazione non fissate sopra: formato preciso di `config.ini`, nomi dei preset, versioni esatte da fissare di SDL3/ImGui/llvm-mingw/CPython (le più recenti stabili al momento del piano, con hash), stile grafico del launcher, ordine delle fasi della barra di avanzamento, mappature predefinite di dettaglio (proposta di partenza: tastiera WASD = Circle Pad, frecce = croce, L/K/I/J = A/B/X/Y in posizione 3DS (destra/basso/alto/sinistra), Q/E = L/R, Invio/Backspace = Start/Select, mouse sullo schermo inferiore = touch).

## 7. Chiarimenti dopo il controllo del costruttore (scelte mie, correggibili)
- **Ricetta di compilazione:** la orchestra un nuovo comando Python `python -m fabstyle_tools.build --variant {jp|en} --data <dir> --sdk <dir> --toolchain <dir>`: estrazione/varianti → `recomp` → compilazione parallela dei `.c` con il clang indicato → collegamento con `sdk/lib`. Stampa righe di avanzamento JSON che il launcher mostra. Flag e define vengono dal CMake attuale e finiscono in un file `sdk/build.json` generato con l'SDK. Il primo compito di R0 verifica che codice generato e runtime compilino con llvm-mingw (oggi solo clang-cl).
- **Cosa mostra l'anteprima tecnica:** la finestra del gioco si apre con i due schermi vuoti e una scritta di stato; il runtime della CPU gira in un thread separato dal ciclo finestra/input/overlay. Quando il gioco si ferma (prima SVC non ancora gestita) la finestra resta aperta con "Il gioco non è ancora giocabile: avviato fino a SVC 0x21 (milestone M1)"; overlay, test dei controlli e impostazioni restano utilizzabili. Accettazione della pre-release: zip pulito, primo avvio completo (import, patch, compilazione, avvio) su una macchina senza strumenti di sviluppo, overlay e input funzionanti, uscita pulita.
- **Dimensioni:** obiettivo zip ≤ 500 MB; llvm-mingw ridotto al solo target x86_64; Python senza pip, test e documentazione. Le misure reali (zip e spazio su disco) si scrivono nel README in R2.
- **Patch:** è accettata solo la versione nota (lista di hash, oggi una voce); altre versioni sono rifiutate con il motivo. Si fissa anche lo SHA-256 dello zip ufficiale e la sua struttura interna (`Citra/0004000000071D00/{romfs, exefs/code.ips}`), misurati durante il piano. Se l'asset non è più scaricabile: messaggio d'errore e scelta c. La romfs della patch resta in `mods/` e la legge il livello file system del runtime (piano kernel/servizi) prima della romfs originale. Non entra nella chiave della cache, perché non viene compilata; la chiave usa il code della variante, che per `en` contiene già `code.ips`.
- **Dump accettati:** `.3ds`/`.cci` (NCSD) e `.cia` decriptati, con l'estrattore esistente. Un dump criptato si riconosce dal flag NoCrypto assente e viene rifiutato. È accettata solo la versione giapponese 1.0 (hash del code.bin già fissato); altre regioni o versioni sono rifiutate con il motivo.
- **Processi e impostazioni:** launcher e overlay usano lo stesso codice ImGui per le impostazioni (libreria condivisa) e lo stesso `config.ini`. Il gioco applica dal vivo ciò che può; per le voci che richiedono ricompilazione o riavvio (lingua) salva la scelta ed esce con un codice "riavvia tramite launcher", e il launcher ricompila se serve e rilancia. Nessun altro canale fra i due processi.
