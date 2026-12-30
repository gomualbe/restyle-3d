# FabStyle nella tua lingua, sul tuo PC, Mac e Steam Deck

[English](README.md) · [Deutsch](README.de.md) · [Español](README.es.md) · [Français](README.fr.md) · **Italiano** · [Português](README.pt.md)

[![Support on Ko-fi](https://img.shields.io/badge/Ko--fi-support%20the%20project-FF5E5B?logo=ko-fi&logoColor=white)](https://ko-fi.com/gomualbe)
[![Latest release](https://img.shields.io/github/v/release/gomualbe/restyle-3d?include_prereleases&label=download)](https://github.com/gomualbe/restyle-3d/releases)

**restyle-3d** ti permette di giocare a **FabStyle** (Nintendo 3DS, uscito solo in Giappone) su Windows, macOS
e Linux, in inglese, tedesco, spagnolo, francese, italiano o portoghese. Prendi la tua copia del gioco, apri il launcher, scegli una lingua e gioca.

> **Ti piace il progetto?** È gratuito e lo faccio nel tempo libero. Un caffè
> su [Ko-fi](https://ko-fi.com/gomualbe) aiuta a portarlo avanti. Grazie a chi ci [sostiene](SUPPORTERS.md)!

## Cosa ottieni

- **Il gioco completo in sei lingue** (inglese, tedesco, spagnolo, francese, italiano, portoghese brasiliano): dialoghi, menu, nomi, glossario, pulsanti ed etichette, nomi dei mesi.
- **Sottotitoli** nella stessa lingua nei filmati e nelle scene con voce.
- **Configurazione con un clic**: il launcher controlla la tua copia e scrive la traduzione. Nient'altro da scaricare.
- **Un'unica finestra**: menu, impostazioni, comandi, stati salvati e il gioco stesso, nella tua lingua. Tastiera, mouse, touch e controller.
- **Filmati fluidi**: il codice del gioco viene compilato una volta per il tuo computer (pochi minuti, opzionale).
- **Windows x64**, **macOS su Apple Silicon** (macOS 12 o successivo), **Linux x64** e **Steam Deck** (AppImage).
- Il giapponese originale è presente nello stesso elenco.

Ti serve il tuo dump **decifrato** della cartuccia giapponese (CTR-P-AFVJ, `.3ds` o `.cci`). Nessun dato
del gioco è incluso.

## Per chi gioca

### Windows

1. Scarica `FabStyle-v<version>-Windows-x64.zip` dalla
   [pagina delle release](https://github.com/gomualbe/restyle-3d/releases) ed estrailo dove preferisci.
2. Apri `FabStyle.exe`.
3. Scegli il tuo dump, seleziona una lingua dall'elenco, conferma e premi **Gioca**.

Ecco fatto. Comandi e risoluzione dei problemi sono in `README.txt` dentro lo zip.

### macOS (Apple Silicon)

1. Scarica `FabStyle-v<version>-macOS-arm64.zip` dalla
   [pagina delle release](https://github.com/gomualbe/restyle-3d/releases) ed estrailo.
2. FabStyle non è notarizzato, quindi macOS lo blocca al primo avvio. Apri il Terminale e lancia
   `xattr -dr com.apple.quarantine ` seguito dal percorso di `FabStyle.app` (trascina l'app nella
   finestra), oppure usa **Apri comunque** in Impostazioni di Sistema > Privacy e Sicurezza.
3. Apri `FabStyle.app` e segui gli stessi passaggi di Windows.

Dati, salvataggi e log si trovano in `~/Library/Application Support/FabStyle/`.

### Linux (x64) e Steam Deck

1. Scarica `FabStyle-v<version>-Linux-x64.AppImage` dalla
   [pagina delle release](https://github.com/gomualbe/restyle-3d/releases) e rendilo eseguibile
   (Proprietà, oppure `chmod +x`).
2. Aprilo e segui gli stessi passaggi di Windows.

Su un **Steam Deck** fallo in modalità desktop, configurazione inclusa, poi aggiungi l'AppImage a Steam come gioco non-Steam: da lì in poi si avvierà anche in modalità gioco.

Richiede glibc 2.35 o successiva (SteamOS 3, Ubuntu 22.04, Debian 12, Fedora 36 o più recenti) e la libreria ALSA. Gli stessi file sono disponibili anche in uno zip. Dati, salvataggi e log si trovano in `~/.local/share/fabstyle/`. La versione Linux è nuova: segnala eventuali problemi.

### RecompLauncher

FabStyle può essere installato anche tramite [RecompLauncher](https://recomplauncher.com): ogni pacchetto include `recomplauncher.json`. Spunta una lingua durante la configurazione e lascia **Filmati fluidi** attivo per generare subito il loro codice. «Gioca» avvia il gioco direttamente; le impostazioni si trovano nella pagina del gioco.

### Filmati fluidi

Dopo la configurazione FabStyle propone di compilare una volta il codice del gioco con il
[3dsrecomp](https://github.com/fearkov/3dsrecomp) incluso (MIT): circa quattro minuti su Windows (con un compilatore C llvm-mingw ridotto) o uno su Mac (con i Command Line Tools di Apple, che propone di installare). Su Linux il compilatore ([Zig](https://ziglang.org)) è già incluso. I filmati vanno poi circa dieci volte più veloci. Puoi saltare questo passaggio; il gioco funziona comunque.

## Versioni

| Versione | Novità |
|----------|--------|
| **v0.5.2** | Dal launcher si può sostenere il progetto: un riquadro Ko-fi con codice QR. README in sei lingue. |
| v0.5.1 | RecompLauncher: «Gioca» apre il gioco direttamente, le impostazioni e i filmati fluidi sono nel launcher, e l'AppImage funziona con esso. |
| v0.5.0 | Menu e gioco in un'unica finestra, pagina dei comandi, stati salvati, tutto nella tua lingua; AppImage per Linux e Steam Deck. |
| v0.4.5 | Tedesco, spagnolo, francese e portoghese brasiliano. |
| v0.4.1 | Italiano, un elenco di lingue nel launcher, una prima versione Linux, voci del glossario sotto la lettera giusta, un centinaio di correzioni in inglese. |
| v0.4.0 | La nostra traduzione inglese, inclusa (nessun download, nessuna patch di terze parti), sottotitoli in inglese, nomi dei mesi, menu audio in inglese. |
| v0.3.3 | macOS su Apple Silicon. |
| v0.3.2 | Filmati fluidi generati automaticamente dopo la configurazione. |
| v0.3.1 | Prima versione stabile. |
| v0.3.0 | Prima versione giocabile, con l'emulatore [Zakuro](https://github.com/fearkov/zakuro) (v0.2.33, MIT). |

Tutti i download: https://github.com/gomualbe/restyle-3d/releases

## Crediti

- **[Zakuro](https://github.com/fearkov/zakuro)** di fearkov (MIT) fa girare il gioco. La v0.2.33 è inclusa
  nel nostro programma, con piccole patch nostre per i sottotitoli e i menu (`packaging/zakuro/`).
- **[3dsrecomp](https://github.com/fearkov/3dsrecomp)** di fearkov (MIT) genera il codice dei filmati fluidi.
- **Il testo inglese** è stato tradotto con Claude e corretto a mano. I sottotitoli sono stati trascritti
  dall'audio del gioco con whisper.cpp e tradotti nello stesso modo.
- **Il testo italiano** è stato tradotto automaticamente con un modello Qwen locale, poi corretto con Claude e a
  mano. Non è stato letto integralmente da una persona: se trovi un errore, apri pure una issue.
- **I testi tedesco, spagnolo, francese e portoghese** sono stati tradotti dal nostro inglese con Claude e, in parte, con un modello Qwen locale corretto con Claude, badando al senso
  e allo spazio sullo schermo. Nemmeno questi sono stati letti per intero da una persona: le correzioni sono benvenute.
- **Grazie a No-Check9467**, la cui [patch inglese](https://github.com/No-Check9467/FabStyle-English)
  ha fatto da elenco di controllo per capire cosa serviva tradurre. Nessuno dei suoi testi o immagini è utilizzato.
- FabStyle è (c) 2011 KOEI TECMO GAMES. Questo progetto non è affiliato a loro né a Nintendo.

Il nostro runtime di ricompilazione statica, che un giorno sostituirà l'emulatore, è in sviluppo.
restyle-3d ha licenza MIT; nessun dato del gioco o codice generato è incluso nel repository.
