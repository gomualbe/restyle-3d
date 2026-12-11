# M2 — Kernel e servizi di base: design

Data: 2026-12-11. Integra `2026-12-10-fabstyle-pc-port-design.md` (sezioni 5.3, 5.4 e milestone M2), che resta l'autorità; dove questo documento precisa o cambia una scelta, lo dice.

## 1. Intento

Oggi l'eseguibile ricompilato si ferma alla prima `svc` (`SVC 0x21 at 0x00104B30`, M1). La M2 dà al gioco un kernel e i servizi di sistema minimi perché esegua tutta la fase di avvio e arrivi al **ciclo principale**, che a ogni frame attende il VBlank della GPU. Niente ancora a schermo: la grafica è la M3. Questo è il gradino che separa "il codice gira" da "il gioco gira", e la base su cui poggiano GPU, input, salvataggi, audio e la diagnosi del blocco post-cutscene.

Approccio approvato dall'utente: **guidato dal gioco**. Prima il nucleo del kernel; poi si esegue il gioco, ogni `svc` e ogni comando IPC sconosciuto viene registrato e il gioco si ferma; si implementa ciò che chiede, nell'ordine in cui lo chiede, fino al ciclo principale. Scartato: implementare a priori tutti i servizi del 3DS (molto più lavoro, gran parte inutile per questo gioco).

## 2. Obiettivi, non-obiettivi, anti-obiettivi

**Obiettivi**
- Kernel HLE: handle e oggetti (event, mutex, semaphore, timer, address arbiter, thread, shared memory, port, session), attese con timeout, memoria (ControlMemory, MapMemoryBlock), tick di sistema, log di Break/OutputDebugString.
- Thread guest reali con un solo thread guest in esecuzione alla volta.
- IPC (`svc 0x32` SendSyncRequest) instradato ai servizi in `src/hle/`.
- Servizi: `srv:`, `APT:U`, `fs:USER`, `cfg:u`, `hid:USER`, `gsp::Gpu` minimale, e stub per tutti gli altri che l'avvio tocca (es. `dsp::DSP`, `ptm`, `ndm`, `ac`).
- Varianti `jp` ed `en`: per `en` il file system legge prima la romfs della patch.
- Chiudere i debiti del Piano 1 elencati in §7.

**Non-obiettivi (M2)**
- Rendering, presentazione dei frame, audio udibile: le richieste GPU/DSP vengono accettate e completate senza effetto visibile o sonoro.
- Compatibilità binaria con i salvataggi di un 3DS reale.
- Applet di sistema (tastiera, errori, home menu), rete, StreetPass, fotocamera.
- Prestazioni: basta che l'avvio arrivi al ciclo principale in tempi ragionevoli.

**Anti-obiettivi** (rendono la M2 un fallimento anche se "funziona")
- Codice GPL o consultato da Citra/Azahar o altri progetti GPL. Fonti ammesse: 3dbrew (documentazione), comportamento osservato del gioco, conoscenza generale.
- Patch del codice del gioco o salti di attese specifici del gioco per "far passare" l'avvio: i servizi devono comportarsi come il sistema documentato. Un'eccezione inevitabile va documentata nel log e nel registro del piano.
- Errori sconosciuti ingoiati in silenzio: ogni richiesta non gestita deve lasciare traccia.

## 3. Criterio di completamento

Con dump reale e `--headless --frames 120` (nuova opzione), entrambe le varianti:
1. eseguono l'avvio senza `svc` o comandi IPC non gestiti in modalità rigorosa;
2. completano **120 attese del VBlank** (WaitSynchronization su un evento legato all'interrupt GSP, risvegliato dal VBlank simulato);
3. stampano `M2: frame loop reached (120 vblank waits)` ed escono con 0.

Si conta un'attesa quando un WaitSynchronization1/N che include l'evento di interrupt GSP registrato dal gioco viene risvegliato da un VBlank, sempre dallo **stesso thread** e per 120 volte di fila senza `UNIMPL`. Le altre attese tra un frame e l'altro sono ammesse. La riga riporta thread e PC dell'attesa, così si vede che è il ciclo principale. La prova visiva arriva con la M3.

Il test pytest esistente con ROM reale (`test_boot.py`, saltato senza dump) passa da "riga M1" a questa riga. In modalità finestra il gioco continua a girare (schermo vuoto) e l'overlay impostazioni funziona come oggi.

## 4. Come funziona

### 4.1 Thread e scheduling
- Ogni thread guest è un thread host con il proprio `CPUContext` (thread-local; il gestore dei fault legge il contesto del thread che ha fallito).
- **Lock globale del kernel**: un solo thread guest esegue codice guest. Il lock si rilascia solo dentro le `svc` bloccanti (wait, sleep, arbitrate, SendSyncRequest che attende) e in `svcSleepThread(0)`/yield.
- Al rilascio, il lock passa al thread pronto con **priorità più alta** (numero più basso, 0x18–0x3F per l'app); a parità, FIFO. Niente preemption a tempo: corrisponde al core applicativo del 3DS, dove i thread dello stesso core cambiano solo su chiamate bloccanti.
- `CreateThread` crea un thread host fermo finché lo scheduler non gli dà il lock; lo stack guest viene allocato dalla memoria indicata dal gioco. `ExitThread` termina il thread host; il thread principale che torna dal punto d'ingresso termina il processo guest.
- Cambio di thread: si azzera `excl_valid` (LDREX/STREX) e si salva/ripristina lo stato FP host (MXCSR) per thread.
- **Core di sistema e attese attive** (scelta del costruttore, generica e non specifica del gioco): i thread creati sul processore 1 usano lo stesso lock, ma lo scheduler concede una rotazione a tempo ai safe point (dopo circa 2 ms di esecuzione continua il lock passa a un altro thread pronto di priorità uguale o superiore). La stessa regola salva i cicli di attesa attiva tra thread (spin su memoria o LDREX/STREX). La prima rotazione a tempo di ogni thread finisce nel log.
- Il processo non riavvia mai il guest al proprio interno: il cambio lingua esce con il codice 3 e il launcher riapre l'eseguibile (regola R5a), mentre halt e fault terminano o congelano il processo. Lo spegnimento può quindi essere semplice: niente reset del kernel in memoria.
- Pausa (overlay impostazioni): i safe point esistenti bloccano il thread guest che ha il lock; gli altri sono già fermi. I timer host (VBlank) continuano ma gli eventi restano solo segnalati.
- Halt o fault in un thread qualsiasi fermano l'intero guest con la logica di uscita esistente (exit 4/5; in finestra stato `faulted`).

### 4.2 Oggetti e attese
- Tabella degli handle per processo; handle speciali `0xFFFF8000` (thread corrente) e `0xFFFF8001` (processo corrente).
- WaitSynchronization1 / WaitSynchronizationN (wait-all e wait-any) con timeout in ns; timeout 0 = poll; `-1` = infinito. Codici di ritorno e semantica di reset (oneshot/sticky/pulse) secondo 3dbrew.
- Timer e timeout usano il clock host monotono; `GetSystemTick` = tempo host convertito a 268.111.856 Hz.
- Address arbiter: tipi Signal, WaitIfLessThan, DecrementAndWaitIfLessThan e varianti con timeout.

### 4.3 Memoria
- Heap (`ControlMemory` COMMIT) a 0x08000000; linear heap a 0x14000000 (virtuale).
- **Precisazione rispetto al design principale:** l'indirizzo fisico FCRAM 0x20000000 non viene mappato come alias. Le conversioni fisico↔virtuale (necessarie a GSP e poi alla GPU) passano da una funzione del runtime (`pa = va - 0x14000000 + 0x20000000` per la linear heap, analogo per la VRAM a 0x1F000000). Evita viste di memoria duplicate e funziona uguale su Linux/macOS.
- Config memory (0x1FF80000) e shared page (0x1FF81000) mappate in sola lettura per il guest con valori plausibili (versione kernel, tipo di memoria dell'app, tick, data/ora aggiornata).
- Memoria condivisa: un blocco creato da un servizio (HID, GSP) vive in memoria guest all'indirizzo dove il gioco lo mappa con `MapMemoryBlock`; il servizio scrive lì. Un blocco creato dal gioco (`CreateMemoryBlock`) usa l'indirizzo che il gioco fornisce.

### 4.4 IPC
- `SendSyncRequest(session)`: il servizio legge il command buffer in TLS+0x80 (header, parametri normali, parametri di traduzione: handle, buffer statici e mappati) e scrive la risposta nello stesso posto.
- `ConnectToPort("srv:")` e `srv:GetServiceHandle` restituiscono sessioni verso oggetti servizio C++ registrati per nome.
- I servizi rispondono in modo sincrono; un servizio che deve "far attendere" il gioco lo fa con eventi che il gioco poi aspetta, come sul 3DS.

### 4.5 Servizi
- **srv:** RegisterClient, GetServiceHandle, EnableNotification (semaforo), notifiche vuote.
- **APT:U:** GetLockHandle, Initialize (eventi notify/resume), Enable, ReceiveParameter/GlanceParameter (wakeup iniziale), NotifyToWait, GetSharedFont se richiesto, comandi di applet con risposte "non disponibile". Ciclo di vita minimo: l'app è sempre in primo piano.
- **fs:USER:** Initialize, OpenArchive/OpenFile/OpenDirectory e operazioni sui file (Read, Write, GetSize, SetSize, Close, Flush), Read/Delete/Create/Rename, FormatSaveData/ExtSaveData.
  - RomFS (archivio SelfNCCH): da `<data>/assets/romfs`, con sovrapposizione `mods/0004000000071D00/romfs` quando la variante è `en` (un file presente nella patch vince).
  - SaveData → `<data>/saves/savedata/`; ExtSaveData → `<data>/saves/extdata/<id>/`. I salvataggi sono **condivisi tra `jp` ed `en`** (stesso titolo, come sull'emulatore con la patch): cambiare lingua mantiene i progressi. Primo avvio: archivio non formattato → codice d'errore documentato, così il gioco esegue la propria formattazione.
  - Percorsi UTF-16 del guest convertiti in UTF-8; rifiutati `..`, percorsi assoluti host e separatori anomali (nessuna uscita dalla cartella dell'archivio).
- **cfg:u:** GetConfigInfoBlk2 per i blocchi letti dal gioco (lingua di sistema giapponese, regione JPN, modello 3DS, nome utente configurabile in `config.ini`, valori di default per il resto), GetRegion, SecureInfoGetRegion.
- **hid:USER:** GetIPCHandles (memoria condivisa + eventi), memoria condivisa con pad e circle pad presi dall'input esistente (`src/game/input`), touch a zero, accelerometro/giroscopio fermi; aggiornamento a frequenza periodica con indice e tick come da 3dbrew.
- **gsp::Gpu (minimale):** RegisterInterruptRelayQueue (evento + memoria condivisa), AcquireRight/ReleaseRight, SetLcdForceBlack, FlushDataCache, InvalidateDataCache, WriteHWRegs/WriteHWRegsWithMask (registri memorizzati, nessun effetto), TriggerCmdReqQueue: i comandi GX vengono consumati dalla coda e completati segnalando gli interrupt corrispondenti (PSC0/PSC1/PPF/P3D/DMA) senza disegnare. Il **VBlank** a 59,83 Hz è un timer host che accoda VBlank0/VBlank1 nella memoria condivisa di ogni client e segnala il suo evento.
- **Stub** (dsp::DSP, ptm:u, ndm:u, ac:u, e qualsiasi altro richiesto dall'avvio): rispondono al singolo comando richiesto con successo o con un errore "non disponibile" plausibile, scelto comando per comando secondo 3dbrew; `dsp::DSP` restituisce gli eventi/semafori necessari e accetta LoadComponent senza eseguire il firmware.

### 4.6 Richieste sconosciute e diagnostica
- Due modalità: **rigorosa** (default nei test e nel criterio di §3): una `svc` o un comando IPC non gestito ferma il guest con `UNIMPL SVC 0x.. at 0x........` o `UNIMPL IPC <servizio> cmd 0x........ at 0x........` ed exit 4; **tollerante** (default in finestra per l'utente finale): registra la stessa riga nel log e restituisce un errore generico al gioco. Vale solo per l'IPC: una `svc` sconosciuta ferma sempre il gioco, anche in modalità tollerante, perché continuare corromperebbe lo stato senza segni visibili.
- `--trace-svc`: ogni `svc` e ogni comando IPC (nome servizio, id comando, risultato) va nel log (`game.log`). È lo strumento principale del lavoro guidato dal gioco.

## 5. Vincoli
- Licenza MIT, nessun codice GPL (vedi anti-obiettivi). Dipendenze nuove solo permissive; la M2 non ne prevede.
- Runtime e servizi in C++17 (`src/runtime/` per kernel e thread, `src/hle/` per i servizi), codice generato C11; accesso alla memoria guest solo con `MEM_*`.
- Windows prima; il codice nuovo non deve introdurre dipendenze Windows fuori da `src/platform` e dai punti già solo-Windows (thread, lock e timer con la libreria standard C++).
- Nessuna modifica a `original_assets/`; niente ROM o dati del gioco nel repository; i test con dati reali restano saltati se il dump manca.
- Flusso di lavoro: implementatori Haiku che abbozzano ogni funzione e test con il modello locale (`qwen4-35b-a3b`), un servizio o un gruppo di comandi per compito; revisori Opus.

## 6. Test
- Unità (doctest): ogni oggetto del kernel e le attese (incluso timeout e priorità), il parser del command buffer IPC, ogni servizio comando per comando con command buffer costruiti a mano, l'overlay della romfs e la protezione dei percorsi del file system.
- Integrazione senza ROM: un piccolo programma guest sintetico (codice ARM assemblato nei test) che crea thread, attende eventi e chiama `srv:` tramite le `svc` reali del runtime.
- Integrazione con ROM (saltata senza dump): il criterio di §3, per `jp` ed `en`.

## 7. Debiti del Piano 1 inclusi
- Salvataggio/ripristino MXCSR attorno alle `svc` e al cambio di thread.
- `excl_valid` azzerato al cambio di thread.
- Dimensione dello stack del thread principale da `exheader.json` invece del valore fisso.
- Controllo SHA-256 del codice caricato contro il manifest del ricompilatore all'avvio (errore chiaro se non coincide).
- `title_id` in `exheader.json`.
- `not_starts` per SHA (falsi inizi di funzione nella variante `en`) se il lavoro guidato dal gioco li incontra.

## 8. Lasciato al costruttore
- Struttura interna delle classi del kernel e dei servizi, formato del log di trace.
- Implementazione del passaggio del lock (condition variable, code per priorità).
- Valori esatti di config memory/shared page e dei blocchi cfg non letti dal gioco.
- Quali comandi degli stub implementare: quelli che il gioco chiede, con il comportamento di 3dbrew.
- Ordine dei compiti, purché ogni compito chiuda con test propri.
