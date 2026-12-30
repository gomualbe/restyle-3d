//! The launcher's words in the six languages, in the order of LANGUAGES.

/// Code in config.ini and for the tools, and name.
pub const LANGUAGES: [(&str, &str); 6] =
    [("en", "English"), ("de", "Deutsch"), ("es", "Español"), ("fr", "Français"), ("it", "Italiano"), ("pt", "Português (Brasil)")];

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub struct Lang(usize);

impl Lang {
    /// The game's language; the system's for the Japanese original and for anything unknown, or else English.
    pub fn of(code: &str) -> Lang {
        Lang::known(code).unwrap_or_else(Lang::system)
    }

    fn known(code: &str) -> Option<Lang> {
        LANGUAGES.iter().position(|(name, _)| *name == code).map(Lang)
    }

    pub fn system() -> Lang {
        static SYSTEM: std::sync::OnceLock<Lang> = std::sync::OnceLock::new();
        *SYSTEM.get_or_init(|| locale().and_then(|name| Lang::known(&name.get(..2)?.to_lowercase())).unwrap_or(Lang(0)))
    }

    /// Its place in LANGUAGES.
    pub fn index(self) -> usize {
        self.0
    }

    pub fn say(self, text: Text) -> &'static str {
        text.words()[self.0]
    }
}

/// The system's language, like "it-IT" or "it_IT.UTF-8".
#[cfg(windows)]
fn locale() -> Option<String> {
    let mut name = [0u16; 85];
    // SAFETY: the buffer is as long as said
    let length = unsafe { windows_sys::Win32::Globalization::GetUserDefaultLocaleName(name.as_mut_ptr(), name.len() as i32) };
    (length > 1).then(|| String::from_utf16_lossy(&name[..length as usize - 1]))
}

#[cfg(target_os = "macos")]
fn locale() -> Option<String> {
    let asked = std::process::Command::new("defaults").args(["read", "-g", "AppleLocale"]).output().ok()?;
    String::from_utf8(asked.stdout).ok()
}

#[cfg(all(unix, not(target_os = "macos")))]
fn locale() -> Option<String> {
    ["LC_ALL", "LC_MESSAGES", "LANG"].iter().find_map(|name| std::env::var(name).ok().filter(|value| !value.is_empty()))
}

macro_rules! texts {
    ($($name:ident: $words:expr,)*) => {
        #[derive(Clone, Copy, PartialEq, Eq, Debug)]
        pub enum Text { $($name),* }
        impl Text {
            #[cfg(test)]
            pub const ALL: &'static [Text] = &[$(Text::$name),*];
            fn words(self) -> [&'static str; 6] {
                match self { $(Text::$name => $words),* }
            }
        }
    };
}

texts! {
    Play: ["Play", "Spielen", "Jugar", "Jouer", "Gioca", "Jogar"],
    Screen: ["Screen", "Bild", "Pantalla", "Écran", "Schermo", "Tela"],
    Sound: ["Sound", "Ton", "Sonido", "Son", "Audio", "Som"],
    Quit: ["Quit", "Beenden", "Salir", "Quitter", "Esci", "Sair"],
    Back: ["Back", "Zurück", "Volver", "Retour", "Indietro", "Voltar"],
    Select: ["Select", "Auswählen", "Elegir", "Choisir", "Scegli", "Escolher"],
    Change: ["Change", "Ändern", "Cambiar", "Changer", "Cambia", "Mudar"],
    Ready: ["Ready to play", "Bereit", "Todo listo", "Prêt à jouer", "Pronto", "Tudo pronto"],
    ReadyNote: [
        "The game starts in this window.\nPress Esc or Home while playing to pause.",
        "Das Spiel startet in diesem Fenster.\nMit Esc oder Home machst du Pause.",
        "El juego se abre en esta ventana.\nPulsa Esc o Home para hacer una pausa.",
        "Le jeu démarre dans cette fenêtre.\nAppuie sur Échap ou Home pour faire une pause.",
        "Il gioco parte in questa finestra.\nPremi Esc o Home per andare in pausa.",
        "O jogo abre nesta janela.\nAperte Esc ou Home para pausar.",
    ],
    Welcome: ["Welcome", "Willkommen", "¡Hola!", "Bienvenue", "Ciao!", "Olá!"],
    PickDump: ["Choose the game...", "Spiel wählen...", "Elegir el juego...", "Choisir le jeu...", "Scegli il gioco...", "Escolher o jogo..."],
    PickOther: ["Another game file...", "Andere Spieldatei...", "Otro archivo...", "Autre fichier...", "Un altro file...", "Outro arquivo..."],
    DumpTitle: ["Your copy of the game", "Deine Kopie des Spiels", "Tu copia del juego", "Ta copie du jeu", "La tua copia del gioco", "Sua cópia do jogo"],
    DumpNote: [
        "Choose your own dump of FabStyle for Nintendo 3DS (Japan, CTR-P-AFVJ): a decrypted .3ds or .cci file.\n\nIt stays where it is. Nothing is sent anywhere.",
        "Wähle deinen eigenen Dump von FabStyle für Nintendo 3DS (Japan, CTR-P-AFVJ): eine entschlüsselte .3ds- oder .cci-Datei.\n\nSie bleibt, wo sie ist. Nichts wird verschickt.",
        "Elige tu propia copia de FabStyle para Nintendo 3DS (Japón, CTR-P-AFVJ): un archivo .3ds o .cci descifrado.\n\nSe queda donde está. No se envía nada.",
        "Choisis ta propre copie de FabStyle pour Nintendo 3DS (Japon, CTR-P-AFVJ) : un fichier .3ds ou .cci déchiffré.\n\nIl reste où il est. Rien n'est envoyé.",
        "Scegli la tua copia di FabStyle per Nintendo 3DS (Giappone, CTR-P-AFVJ): un file .3ds o .cci decifrato.\n\nResta dov'è. Non viene inviato nulla.",
        "Escolha a sua cópia de FabStyle para Nintendo 3DS (Japão, CTR-P-AFVJ): um arquivo .3ds ou .cci descriptografado.\n\nEle fica onde está. Nada é enviado.",
    ],
    GameFile: ["Nintendo 3DS game", "Nintendo-3DS-Spiel", "Juego de Nintendo 3DS", "Jeu Nintendo 3DS", "Gioco Nintendo 3DS", "Jogo de Nintendo 3DS"],
    WrongDump: ["Not the right file", "Nicht die richtige Datei", "No es el archivo correcto", "Ce n'est pas le bon fichier", "Non è il file giusto", "Não é o arquivo certo"],
    WrongDumpNote: [
        "It must be the Japanese FabStyle, complete and decrypted. Choose another file.",
        "Es muss das japanische FabStyle sein, vollständig und entschlüsselt. Wähle eine andere Datei.",
        "Tiene que ser el FabStyle japonés, completo y descifrado. Elige otro archivo.",
        "Il faut le FabStyle japonais, complet et déchiffré. Choisis un autre fichier.",
        "Dev'essere il FabStyle giapponese, completo e decifrato. Scegli un altro file.",
        "Precisa ser o FabStyle japonês, completo e descriptografado. Escolha outro arquivo.",
    ],
    DumpGone: ["The game file is gone", "Die Spieldatei fehlt", "Falta el archivo del juego", "Le fichier du jeu a disparu", "Il file del gioco non c'è più", "O arquivo do jogo sumiu"],
    DumpGoneNote: [
        "It was moved or deleted. Choose it again.",
        "Sie wurde verschoben oder gelöscht. Wähle sie noch einmal.",
        "Se ha movido o borrado. Elígelo otra vez.",
        "Il a été déplacé ou supprimé. Choisis-le à nouveau.",
        "È stato spostato o eliminato. Sceglilo di nuovo.",
        "Ele foi movido ou apagado. Escolha de novo.",
    ],
    Language: ["Language", "Sprache", "Idioma", "Langue", "Lingua", "Idioma"],
    LanguageNote: [
        "The language of the game and of this menu. Getting the game ready takes a moment. You can change it later.",
        "Die Sprache des Spiels und dieses Menüs. Das Vorbereiten dauert einen Moment. Du kannst sie später ändern.",
        "El idioma del juego y de este menú. Preparar el juego lleva un momento. Puedes cambiarlo después.",
        "La langue du jeu et de ce menu. La préparation prend un instant. Tu pourras en changer plus tard.",
        "La lingua del gioco e di questo menu. La preparazione richiede un momento. Puoi cambiarla dopo.",
        "O idioma do jogo e deste menu. Preparar o jogo leva um momento. Você pode mudar depois.",
    ],
    Original: ["Japanese (original)", "Japanisch (Original)", "Japonés (original)", "Japonais (original)", "Giapponese (originale)", "Japonês (original)"],
    OriginalNote: [
        "The game as it came out, without a translation.",
        "Das Spiel, wie es erschienen ist, ohne Übersetzung.",
        "El juego tal como salió, sin traducir.",
        "Le jeu tel qu'il est sorti, sans traduction.",
        "Il gioco com'è uscito, senza traduzione.",
        "O jogo como foi lançado, sem tradução.",
    ],
    Preparing: ["Getting ready", "Wird vorbereitet", "Preparando", "Préparation", "Preparazione", "Preparando"],
    PreparingNote: [
        "FabStyle checks your copy and writes the texts in your language.",
        "FabStyle prüft deine Kopie und schreibt die Texte in deiner Sprache.",
        "FabStyle comprueba tu copia y escribe los textos en tu idioma.",
        "FabStyle vérifie ta copie et écrit les textes dans ta langue.",
        "FabStyle controlla la tua copia e scrive i testi nella tua lingua.",
        "O FabStyle confere a sua cópia e escreve os textos no seu idioma.",
    ],
    PrepareFailed: ["Something went wrong", "Etwas ist schiefgegangen", "Algo ha fallado", "Un problème est survenu", "Qualcosa è andato storto", "Algo deu errado"],
    Movies: ["Smooth movies", "Flüssige Filme", "Vídeos fluidos", "Vidéos fluides", "Filmati fluidi", "Vídeos fluidos"],
    MoviesNote: [
        "FabStyle builds the game's code for this computer, so the movies run smoothly. It takes a few minutes, only once.\n\nYou can skip it: the game works anyway, with slower movies. FabStyle asks again next time.",
        "FabStyle baut den Code des Spiels für diesen Computer, damit die Filme flüssig laufen. Das dauert ein paar Minuten, nur einmal.\n\nDu kannst es überspringen: Das Spiel läuft auch so, nur mit langsameren Filmen. FabStyle fragt beim nächsten Mal wieder.",
        "FabStyle compila el código del juego para este ordenador y así los vídeos van fluidos. Tarda unos minutos, solo una vez.\n\nPuedes saltarlo: el juego funciona igual, con vídeos más lentos. FabStyle volverá a preguntar la próxima vez.",
        "FabStyle compile le code du jeu pour cet ordinateur, pour des vidéos fluides. Cela prend quelques minutes, une seule fois.\n\nTu peux passer : le jeu marche quand même, avec des vidéos plus lentes. FabStyle redemandera la prochaine fois.",
        "FabStyle compila il codice del gioco per questo computer, così i filmati sono fluidi. Ci vuole qualche minuto, una volta sola.\n\nPuoi saltare: il gioco va lo stesso, con filmati più lenti. FabStyle lo richiede la prossima volta.",
        "O FabStyle compila o código do jogo para este computador, e assim os vídeos ficam fluidos. Leva alguns minutos, só uma vez.\n\nVocê pode pular: o jogo funciona mesmo assim, com vídeos mais lentos. O FabStyle pergunta de novo na próxima vez.",
    ],
    MoviesFailedNote: [
        "The code for smooth movies wasn't built. The game works anyway, with slower movies.",
        "Der Code für flüssige Filme wurde nicht gebaut. Das Spiel läuft trotzdem, mit langsameren Filmen.",
        "No se ha podido compilar el código de los vídeos fluidos. El juego funciona igual, con vídeos más lentos.",
        "Le code des vidéos fluides n'a pas pu être compilé. Le jeu marche quand même, avec des vidéos plus lentes.",
        "Il codice per i filmati fluidi non è stato compilato. Il gioco va lo stesso, con filmati più lenti.",
        "O código dos vídeos fluidos não foi compilado. O jogo funciona mesmo assim, com vídeos mais lentos.",
    ],
    CompilerNote: [
        "Smooth movies need a C compiler, and this computer has none.\n\nMac: install Apple's free tools from here. Linux: install gcc or clang (Debian, Ubuntu: sudo apt install gcc). Then check again.\n\nOr skip: the game works anyway, with slower movies.",
        "Flüssige Filme brauchen einen C-Compiler, und dieser Computer hat keinen.\n\nMac: Installiere Apples kostenlose Werkzeuge von hier aus. Linux: Installiere gcc oder clang (Debian, Ubuntu: sudo apt install gcc). Prüfe dann noch einmal.\n\nOder überspringe es: Das Spiel läuft auch so, mit langsameren Filmen.",
        "Los vídeos fluidos necesitan un compilador de C y este ordenador no tiene ninguno.\n\nMac: instala desde aquí las herramientas gratuitas de Apple. Linux: instala gcc o clang (Debian, Ubuntu: sudo apt install gcc). Luego comprueba otra vez.\n\nO sáltalo: el juego funciona igual, con vídeos más lentos.",
        "Les vidéos fluides demandent un compilateur C, et cet ordinateur n'en a pas.\n\nMac : installe d'ici les outils gratuits d'Apple. Linux : installe gcc ou clang (Debian, Ubuntu : sudo apt install gcc). Puis vérifie à nouveau.\n\nOu passe : le jeu marche quand même, avec des vidéos plus lentes.",
        "I filmati fluidi richiedono un compilatore C, e su questo computer non c'è.\n\nMac: installa da qui gli strumenti gratuiti di Apple. Linux: installa gcc o clang (Debian, Ubuntu: sudo apt install gcc). Poi ricontrolla.\n\nOppure salta: il gioco va lo stesso, con filmati più lenti.",
        "Os vídeos fluidos precisam de um compilador C, e este computador não tem nenhum.\n\nMac: instale daqui as ferramentas gratuitas da Apple. Linux: instale gcc ou clang (Debian, Ubuntu: sudo apt install gcc). Depois verifique de novo.\n\nOu pule: o jogo funciona mesmo assim, com vídeos mais lentos.",
    ],
    InstallTools: ["Install Apple's tools", "Apples Werkzeuge installieren", "Instalar herramientas", "Installer les outils", "Installa gli strumenti", "Instalar ferramentas"],
    CheckAgain: ["Check again", "Noch einmal prüfen", "Comprobar otra vez", "Vérifier à nouveau", "Ricontrolla", "Verificar de novo"],
    Cancel: ["Cancel", "Abbrechen", "Cancelar", "Annuler", "Annulla", "Cancelar"],
    Skip: ["Skip", "Überspringen", "Saltar", "Passer", "Salta", "Pular"],
    Details: ["Details", "Details", "Detalles", "Détails", "Dettagli", "Detalhes"],
    Log: ["Log", "Protokoll", "Registro", "Journal", "Registro", "Registro"],
    Failed: ["The game didn't start", "Das Spiel startet nicht", "El juego no se abre", "Le jeu ne démarre pas", "Il gioco non è partito", "O jogo não abriu"],
    Stopped: ["The game stopped", "Das Spiel wurde beendet", "El juego se ha parado", "Le jeu s'est arrêté", "Il gioco si è fermato", "O jogo parou"],
    StoppedNote: [
        "Something went wrong while you played. What you saved in the game is still there.",
        "Beim Spielen ist etwas schiefgegangen. Was du im Spiel gespeichert hast, ist noch da.",
        "Algo ha fallado mientras jugabas. Lo que guardaste en el juego sigue ahí.",
        "Un problème est survenu pendant le jeu. Ce que tu as sauvegardé dans le jeu est toujours là.",
        "Qualcosa è andato storto mentre giocavi. Quello che hai salvato nel gioco c'è ancora.",
        "Algo deu errado enquanto você jogava. O que você salvou no jogo continua lá.",
    ],
    Saved: ["Saved in slot", "Gesichert auf Platz", "Guardado en la ranura", "Sauvé, emplacement", "Salvato, posizione", "Salvo no espaço"],
    Loaded: ["Loaded slot", "Geladen von Platz", "Cargada la ranura", "Chargé, emplacement", "Caricata la posizione", "Carregado o espaço"],
    NothingSaved: ["Nothing saved in slot", "Nichts gesichert auf Platz", "Nada guardado en la ranura", "Rien dans l'emplacement", "Nessuno stato nella posizione", "Nada salvo no espaço"],
    NotSaved: ["The state wasn't saved", "Der Stand wurde nicht gesichert", "No se ha guardado el estado", "L'état n'a pas été sauvé", "Lo stato non è stato salvato", "O estado não foi salvo"],
    NotLoaded: ["The state wasn't loaded", "Der Stand wurde nicht geladen", "No se ha cargado el estado", "L'état n'a pas été chargé", "Lo stato non è stato caricato", "O estado não foi carregado"],
    Slow: [
        "The graphics card can't be used, so the game runs slowly. Updating its driver usually helps.",
        "Die Grafikkarte ist nicht nutzbar, das Spiel läuft langsam. Meist hilft ein neuer Treiber.",
        "No se puede usar la tarjeta gráfica y el juego irá lento. Suele bastar con actualizar su controlador.",
        "La carte graphique est inutilisable, le jeu sera lent. Mettre à jour son pilote suffit souvent.",
        "La scheda grafica non si può usare e il gioco va lento. Di solito basta aggiornare il driver.",
        "Não dá para usar a placa de vídeo, e o jogo fica lento. Atualizar o driver costuma resolver.",
    ],
    Controls: ["Controls", "Steuerung", "Controles", "Commandes", "Comandi", "Controles"],
    ControlsNote: [
        "Choose which keys and buttons play the game. The mouse or a finger touches the bottom screen.\n\nWhile you play: Esc or Home pauses, F5 saves the state, F8 loads it, F11 is full screen, and holding Tab speeds the game up.",
        "Wähle, mit welchen Tasten du spielst. Maus oder Finger berühren den unteren Bildschirm.\n\nIm Spiel: Esc oder Home für Pause, F5 sichert den Stand, F8 lädt ihn, F11 für Vollbild, und mit gehaltenem Tab läuft das Spiel schneller.",
        "Elige con qué teclas y botones juegas. El ratón o el dedo tocan la pantalla inferior.\n\nMientras juegas: Esc o Home para la pausa, F5 guarda el estado, F8 lo carga, F11 pone la pantalla completa y mantener Tab acelera el juego.",
        "Choisis les touches et boutons du jeu. La souris ou le doigt touchent l'écran du bas.\n\nEn jeu : Échap ou Home met en pause, F5 sauve l'état, F8 le charge, F11 passe en plein écran, et maintenir Tab accélère le jeu.",
        "Scegli con quali tasti giocare. Il mouse o il dito toccano lo schermo inferiore.\n\nMentre giochi: Esc o Home per la pausa, F5 salva lo stato, F8 lo carica, F11 mette a schermo intero e tenendo Tab il gioco accelera.",
        "Escolha com quais teclas e botões jogar. O mouse ou o dedo tocam a tela de baixo.\n\nEnquanto joga: Esc ou Home pausa, F5 salva o estado, F8 carrega, F11 deixa em tela cheia, e segurar Tab acelera o jogo.",
    ],
    Controller: ["Controller", "Controller", "Mando", "Manette", "Controller", "Controle"],
    KeysNote: [
        "Pick a button of the console, then press the key for it. Esc leaves it as it is.\n\nA key already in use swaps places. Letters are named as on a US keyboard.",
        "Wähle eine Taste der Konsole und drücke dann die gewünschte Taste. Esc ändert nichts.\n\nEine schon belegte Taste tauscht den Platz. Buchstaben heißen wie auf einer US-Tastatur.",
        "Elige un botón de la consola y pulsa la tecla que quieras. Esc lo deja como está.\n\nSi la tecla ya se usa, se intercambian. Las letras son las de un teclado de EE. UU.",
        "Choisis un bouton de la console, puis appuie sur la touche voulue. Échap ne change rien.\n\nUne touche déjà prise est échangée. Les lettres sont celles d'un clavier américain.",
        "Scegli un tasto della console, poi premi quello che vuoi usare. Esc lo lascia com'è.\n\nSe è già occupato, i due si scambiano. Le lettere sono quelle di una tastiera americana.",
        "Escolha um botão do console e aperte a tecla que quiser. Esc deixa como está.\n\nSe a tecla já estiver em uso, as duas trocam. As letras são as de um teclado americano.",
    ],
    PadNote: [
        "Pick a button of the console, then press the controller's button for it. Esc leaves it as it is.\n\nA button already in use swaps places. The left stick is always the Circle Pad.",
        "Wähle eine Taste der Konsole und drücke dann die am Controller. Esc ändert nichts.\n\nEine schon belegte Taste tauscht den Platz. Der linke Stick ist immer das Schiebepad.",
        "Elige un botón de la consola y pulsa el del mando. Esc lo deja como está.\n\nSi ya se usa, se intercambian. El stick izquierdo es siempre el botón deslizante.",
        "Choisis un bouton de la console, puis appuie sur celui de la manette. Échap ne change rien.\n\nUn bouton déjà pris est échangé. Le stick gauche est toujours le pad circulaire.",
        "Scegli un tasto della console, poi premi quello del controller. Esc lo lascia com'è.\n\nSe è già occupato, i due si scambiano. La levetta sinistra è sempre il pad scorrevole.",
        "Escolha um botão do console e aperte o do controle. Esc deixa como está.\n\nSe já estiver em uso, os dois trocam. O analógico esquerdo é sempre o Circle Pad.",
    ],
    PressKey: ["press a key...", "Taste drücken...", "pulsa una tecla...", "appuie...", "premi un tasto...", "aperte uma tecla..."],
    PressButton: ["press a button...", "Taste drücken...", "pulsa un botón...", "appuie...", "premi un tasto...", "aperte um botão..."],
    CrossPad: ["D-pad", "Steuerkreuz", "Cruceta", "Croix", "Pulsantiera +", "Direcional"],
    CirclePad: ["Circle Pad", "Schiebepad", "Botón deslizante", "Pad circulaire", "Pad scorrevole", "Circle Pad"],
    AsBefore: ["Reset", "Zurücksetzen", "Restablecer", "Réinitialiser", "Ripristina", "Restaurar"],
    About: ["About", "Über", "Acerca de", "À propos", "Informazioni", "Sobre"],
    AboutNote: [
        "An unofficial, free project, not affiliated with the rights holders. No game data is included: everything comes from your own copy.\n\nMIT License. The game runs on Zakuro by fearkov (MIT). The translations are this project's own, partly drafted with AI.",
        "Ein inoffizielles, kostenloses Projekt ohne Verbindung zu den Rechteinhabern. Es enthält keine Spieldaten: Alles kommt aus deiner eigenen Kopie.\n\nMIT-Lizenz. Das Spiel läuft auf Zakuro von fearkov (MIT). Die Übersetzungen stammen vom Projekt selbst, teils mit KI entworfen.",
        "Un proyecto no oficial y gratuito, sin relación con los titulares de los derechos. No incluye datos del juego: todo sale de tu propia copia.\n\nLicencia MIT. El juego funciona con Zakuro, de fearkov (MIT). Las traducciones son del propio proyecto, en parte redactadas con IA.",
        "Un projet gratuit et non officiel, sans lien avec les ayants droit. Aucune donnée du jeu n'est incluse : tout vient de ta propre copie.\n\nLicence MIT. Le jeu tourne sur Zakuro, de fearkov (MIT). Les traductions sont celles du projet, en partie rédigées avec l'IA.",
        "Un progetto non ufficiale e gratuito, non legato ai titolari dei diritti. Non contiene dati del gioco: tutto viene dalla tua copia.\n\nLicenza MIT. Il gioco gira su Zakuro di fearkov (MIT). Le traduzioni sono del progetto stesso, in parte abbozzate con l'IA.",
        "Um projeto não oficial e gratuito, sem ligação com os donos dos direitos. Não inclui dados do jogo: tudo vem da sua própria cópia.\n\nLicença MIT. O jogo roda no Zakuro, de fearkov (MIT). As traduções são do próprio projeto, em parte rascunhadas com IA.",
    ],
    Support: ["Support the project", "Projekt unterstützen", "Apoyar el proyecto", "Soutenir le projet", "Sostieni il progetto", "Apoiar o projeto"],
    SupportNote: [
        "Opens the Ko-fi page in your browser. Or scan the code with your phone.",
        "Öffnet die Ko-fi-Seite im Browser. Oder scanne den Code mit dem Handy.",
        "Abre la página de Ko-fi en el navegador. O escanea el código con el móvil.",
        "Ouvre la page Ko-fi dans le navigateur. Ou scanne le code avec ton téléphone.",
        "Apre la pagina Ko-fi nel browser. Oppure inquadra il codice col telefono.",
        "Abre a página do Ko-fi no navegador. Ou escaneie o código com o celular.",
    ],
    LikeIt: ["Do you like FabStyle?", "Gefällt dir FabStyle?", "¿Te gusta FabStyle?", "FabStyle te plaît ?", "Ti piace FabStyle?", "Gosta do FabStyle?"],
    Coffee: [
        "It is free, made in my spare time. Buy me a coffee: scan the code.",
        "Kostenlos, in der Freizeit gemacht. Ein Kaffee für mich: Code scannen.",
        "Es gratis, hecho en mi tiempo libre. Invítame a un café: escanea el código.",
        "Gratuit, fait sur mon temps libre. Offre-moi un café : scanne le code.",
        "È gratuito e fatto nel tempo libero. Offrimi un caffè: inquadra il codice.",
        "É gratuito, feito no meu tempo livre. Me pague um café: escaneie o código.",
    ],
    Notices: ["Licenses", "Lizenzen", "Licencias", "Licences", "Licenze", "Licenças"],
    Folder: ["Saves folder", "Speicherordner", "Carpeta de partidas", "Dossier des sauvegardes", "Cartella dei salvataggi", "Pasta dos jogos salvos"],
    Paused: ["Paused", "Pause", "Pausa", "Pause", "Pausa", "Pausa"],
    Resume: ["Resume", "Weiter", "Continuar", "Reprendre", "Riprendi", "Continuar"],
    SaveState: ["Save state", "Stand sichern", "Guardar estado", "Sauver l'état", "Salva stato", "Salvar estado"],
    LoadState: ["Load state", "Stand laden", "Cargar estado", "Charger l'état", "Carica stato", "Carregar estado"],
    Slot: ["Slot", "Platz", "Ranura", "Emplacement", "Posizione", "Espaço"],
    Empty: ["empty", "leer", "vacía", "vide", "vuota", "vazio"],
    ToMenu: ["Back to the menu", "Zum Menü", "Ir al menú", "Retour au menu", "Torna al menu", "Voltar ao menu"],
    ToMenuNote: [
        "Save in the game first: what you haven't saved is lost.",
        "Speichere erst im Spiel, sonst geht dein Fortschritt verloren.",
        "Guarda antes en el juego o perderás lo que no esté guardado.",
        "Sauvegarde d'abord dans le jeu, sinon tu perds ta progression.",
        "Salva prima nel gioco: quello che non hai salvato va perso.",
        "Salve antes no jogo: o que não foi salvo se perde.",
    ],
    StateNote: [
        "A state keeps this exact moment. It doesn't replace the game's own save.",
        "Ein Stand hält genau diesen Moment fest. Er ersetzt nicht das Speichern im Spiel.",
        "Un estado guarda este momento exacto. No sustituye a la partida guardada en el juego.",
        "Un état garde ce moment précis. Il ne remplace pas la sauvegarde du jeu.",
        "Uno stato conserva questo momento esatto. Non sostituisce il salvataggio del gioco.",
        "Um estado guarda este momento exato. Não substitui o salvamento do jogo.",
    ],
    Layout: ["Screens", "Anordnung", "Pantallas", "Écrans", "Schermi", "Telas"],
    Stacked: ["Stacked", "Übereinander", "Apiladas", "Superposés", "Sovrapposti", "Empilhadas"],
    SideBySide: ["Side by side", "Nebeneinander", "Lado a lado", "Côte à côte", "Affiancati", "Lado a lado"],
    LargeTop: ["Large top", "Oben groß", "Superior grande", "Grand en haut", "Grande sopra", "Grande em cima"],
    TopOnly: ["Top only", "Nur oben", "Solo superior", "Haut seul", "Solo sopra", "Só a de cima"],
    BottomOnly: ["Bottom only", "Nur unten", "Solo inferior", "Bas seul", "Solo sotto", "Só a de baixo"],
    Detail: ["3D detail", "3D-Details", "Detalle 3D", "Détail 3D", "Dettaglio 3D", "Detalhe 3D"],
    DetailNote: [
        "Higher is sharper and asks more of the graphics card. Used the next time the game starts.",
        "Höher ist schärfer und fordert die Grafikkarte mehr. Gilt ab dem nächsten Spielstart.",
        "Más alto es más nítido y exige más a la gráfica. Se aplica al volver a abrir el juego.",
        "Plus haut, c'est plus net mais plus lourd pour la carte graphique. Pris en compte au prochain démarrage du jeu.",
        "Più alto è più nitido e impegna di più la scheda grafica. Vale dal prossimo avvio del gioco.",
        "Mais alto é mais nítido e exige mais da placa de vídeo. Vale na próxima vez que o jogo abrir.",
    ],
    Filter: ["Picture", "Bildglättung", "Imagen", "Image", "Immagine", "Imagem"],
    Smooth: ["Smooth", "Weich", "Suave", "Douce", "Morbida", "Suave"],
    Sharp: ["Sharp", "Scharf", "Nítida", "Nette", "Nitida", "Nítida"],
    Pixels: ["Pixels", "Pixel", "Píxeles", "Pixels", "Pixel", "Pixels"],
    FullScreen: ["Full screen", "Vollbild", "Pantalla completa", "Plein écran", "Schermo intero", "Tela cheia"],
    FrameRate: ["Show frame rate", "Bildrate zeigen", "Mostrar FPS", "Afficher les FPS", "Mostra gli FPS", "Mostrar FPS"],
    Volume: ["Volume", "Lautstärke", "Volumen", "Volume", "Volume", "Volume"],
    Mute: ["Mute", "Stumm", "Silencio", "Muet", "Muto", "Mudo"],
    On: ["On", "An", "Sí", "Oui", "Sì", "Sim"],
    Off: ["Off", "Aus", "No", "Non", "No", "Não"],
    Keyboard: ["Keyboard", "Tastatur", "Teclado", "Clavier", "Tastiera", "Teclado"],
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_text_is_there_in_every_language() {
        for text in Text::ALL {
            assert!(text.words().iter().all(|words| !words.trim().is_empty()), "{text:?}");
        }
        assert_eq!(Lang::of("it").say(Text::Play), "Gioca");
        assert_eq!(Lang::of("jp"), Lang::system());
    }
}
