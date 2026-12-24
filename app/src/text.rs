//! The launcher's words in the six languages, in the order of LANGUAGES.

/// Code in config.ini and for the tools, and name.
pub const LANGUAGES: [(&str, &str); 6] =
    [("en", "English"), ("de", "Deutsch"), ("es", "Español"), ("fr", "Français"), ("it", "Italiano"), ("pt", "Português (Brasil)")];

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub struct Lang(usize);

impl Lang {
    /// The game's language; English for the Japanese original and for anything unknown.
    pub fn of(code: &str) -> Lang {
        Lang(LANGUAGES.iter().position(|(name, _)| *name == code).unwrap_or(0))
    }

    pub fn say(self, text: Text) -> &'static str {
        text.words()[self.0]
    }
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
    NotReady: ["Not set up yet", "Noch nicht eingerichtet", "Falta la preparación", "Pas encore prêt", "Da preparare", "Falta preparar"],
    NotReadyNote: [
        "Set the game up with FabStyle 0.4.5 first.",
        "Richte das Spiel zuerst mit FabStyle 0.4.5 ein.",
        "Prepara antes el juego con FabStyle 0.4.5.",
        "Prépare d'abord le jeu avec FabStyle 0.4.5.",
        "Prepara prima il gioco con FabStyle 0.4.5.",
        "Prepare antes o jogo com o FabStyle 0.4.5.",
    ],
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
        assert_eq!(Lang::of("jp"), Lang::of("en"));
    }
}
