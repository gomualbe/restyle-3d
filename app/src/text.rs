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
