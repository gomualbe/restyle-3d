# FabStyle dans ta langue, sur ton PC, Mac et Steam Deck

[English](README.md) · [Deutsch](README.de.md) · [Español](README.es.md) · **Français** · [Italiano](README.it.md) · [Português](README.pt.md)

[![Support on Ko-fi](https://img.shields.io/badge/Ko--fi-support%20the%20project-FF5E5B?logo=ko-fi&logoColor=white)](https://ko-fi.com/gomualbe)
[![Latest release](https://img.shields.io/github/v/release/gomualbe/restyle-3d?include_prereleases&label=download)](https://github.com/gomualbe/restyle-3d/releases)

**restyle-3d** te permet de jouer à **FabStyle** (Nintendo 3DS, sorti uniquement au Japon) sur Windows, macOS
et Linux, en anglais, allemand, espagnol, français, italien ou portugais. Prends ta propre copie du jeu, ouvre le lanceur, choisis une langue et joue.

> **Le projet te plaît ?** Il est gratuit et fait sur mon temps libre. Un café sur
> [Ko-fi](https://ko-fi.com/gomualbe) permet de le poursuivre. Merci à [celles et ceux qui nous soutiennent](SUPPORTERS.md) !

## Ce que tu obtiens

- **Tout le jeu en six langues** (anglais, allemand, espagnol, français, italien, portugais du Brésil) : dialogues, menus, noms, glossaire, boutons et étiquettes, noms des mois.
- **Sous-titres** dans la même langue dans les vidéos et les scènes doublées.
- **Installation en un clic** : le lanceur vérifie ta copie et écrit la traduction. Rien d'autre à télécharger.
- **Une seule fenêtre** : menu, réglages, commandes, états sauvegardés et le jeu lui-même, dans ta langue. Clavier, souris, tactile et manettes.
- **Vidéos fluides** : le code du jeu est compilé une fois pour ton ordinateur (quelques minutes, optionnel).
- **Windows x64**, **macOS sur Apple Silicon** (macOS 12 ou ultérieur), **Linux x64** et **Steam Deck** (AppImage).
- Le japonais original est aussi dans la liste.

Tu as besoin de ton propre dump **déchiffré** de la cartouche japonaise (CTR-P-AFVJ, `.3ds` ou `.cci`). Aucune donnée
de jeu n'est incluse.

## Joueurs

### Windows

1. Télécharge `FabStyle-v<version>-Windows-x64.zip` depuis la
   [page des Releases](https://github.com/gomualbe/restyle-3d/releases) et décompresse-le où tu veux.
2. Ouvre `FabStyle.exe`.
3. Choisis ton dump, sélectionne une langue dans la liste, confirme, puis appuie sur **Jouer**.

C'est tout. Les commandes et le dépannage sont dans `README.txt` à l'intérieur du zip.

### macOS (Apple Silicon)

1. Télécharge `FabStyle-v<version>-macOS-arm64.zip` depuis la
   [page des Releases](https://github.com/gomualbe/restyle-3d/releases) et décompresse-le.
2. FabStyle n'est pas notarisé, donc macOS le bloque au premier lancement. Dans le Terminal, lance
   `xattr -dr com.apple.quarantine ` suivi du chemin vers `FabStyle.app` (glisse l'app dans la
   fenêtre), ou utilise **Ouvrir quand même** dans Réglages Système > Confidentialité et sécurité.
3. Ouvre `FabStyle.app` et suis les mêmes étapes que sur Windows.

Les données, sauvegardes et logs sont dans `~/Library/Application Support/FabStyle/`.

### Linux (x64) et Steam Deck

1. Télécharge `FabStyle-v<version>-Linux-x64.AppImage` depuis la
   [page des Releases](https://github.com/gomualbe/restyle-3d/releases) et rends-le exécutable
   (Propriétés, ou `chmod +x`).
2. Ouvre-le et suis les mêmes étapes que sur Windows.

Sur un **Steam Deck**, fais-le en mode bureau, installation comprise, puis ajoute l'AppImage à Steam
comme jeu hors Steam : à partir de là il se lance aussi en mode jeu.

Il faut glibc 2.35 ou plus récent (SteamOS 3, Ubuntu 22.04, Debian 12, Fedora 36 ou plus) et la
bibliothèque ALSA. Les mêmes fichiers sont aussi disponibles en zip. Les données, sauvegardes et logs
sont dans `~/.local/share/fabstyle/`. La version Linux est récente : merci de signaler les problèmes.

### RecompLauncher

FabStyle peut aussi être installé depuis [RecompLauncher](https://recomplauncher.com) : chaque paquet
inclut `recomplauncher.json`. Coche une langue pendant la configuration, et laisse **Vidéos fluides**
activé pour compiler leur code à ce moment-là. « Jouer » lance le jeu directement ; ses réglages se trouvent
sur la page du jeu.

### Vidéos fluides

Après la configuration, FabStyle propose de compiler une fois le code du jeu avec le
[3dsrecomp](https://github.com/fearkov/3dsrecomp) inclus (MIT) : environ quatre minutes sur Windows
(avec un compilateur C llvm-mingw réduit) ou une sur Mac (avec les Command Line Tools d'Apple, dont il
propose l'installation). Sur Linux le compilateur ([Zig](https://ziglang.org)) est inclus.
Les vidéos tournent ensuite environ dix fois plus vite. Tu peux passer cette étape ; le jeu fonctionne
quand même.

## Versions

| Version | Nouveautés |
|---------|------------|
| **v0.5.2** | Le lanceur permet de soutenir le projet : un encadré Ko-fi avec un QR code. README en six langues. |
| v0.5.1 | RecompLauncher : « Jouer » lance le jeu directement, les réglages et les vidéos fluides sont dans le lanceur, et l'AppImage fonctionne avec. |
| v0.5.0 | Menu et jeu dans une seule fenêtre, page des commandes, états sauvegardés, tout dans ta langue ; AppImage pour Linux et Steam Deck. |
| v0.4.5 | Allemand, espagnol, français et portugais brésilien. |
| v0.4.1 | Italien, une liste de langues dans le lanceur, une première version Linux, les entrées du glossaire sous la bonne lettre, une centaine de corrections en anglais. |
| v0.4.0 | Notre propre traduction anglaise, incluse (pas de téléchargement, pas de patch tiers), sous-titres anglais, noms des mois, menu du son en anglais. |
| v0.3.3 | macOS sur Apple Silicon. |
| v0.3.2 | Vidéos fluides générées automatiquement après l'installation. |
| v0.3.1 | Première version stable. |
| v0.3.0 | Première version jouable, avec l'émulateur [Zakuro](https://github.com/fearkov/zakuro) (v0.2.33, MIT). |

Tous les téléchargements : https://github.com/gomualbe/restyle-3d/releases

## Crédits

- **[Zakuro](https://github.com/fearkov/zakuro)** par fearkov (MIT) fait tourner le jeu. La v0.2.33 est incluse
  dans notre programme, avec de petits patches de notre part pour les sous-titres et les menus (`packaging/zakuro/`).
- **[3dsrecomp](https://github.com/fearkov/3dsrecomp)** par fearkov (MIT) génère le code des vidéos fluides.
- **Le texte anglais** a été traduit avec Claude puis corrigé à la main. Les sous-titres ont été transcrits
  de l'audio du jeu avec whisper.cpp et traduits de la même façon.
- **Le texte italien** a été traduit automatiquement avec un modèle Qwen local, puis corrigé avec Claude et à la
  main. Il n'a pas été relu intégralement par une personne : si tu trouves une erreur, merci d'ouvrir une issue.
- **Les textes allemand, espagnol, français et portugais** ont été traduits depuis notre anglais avec Claude et, en partie, un modèle Qwen local corrigé avec Claude, en respectant le sens
  et l'espace disponible à l'écran. Ils n'ont pas non plus été relus intégralement par une personne : les corrections sont les bienvenues.
- **Merci à No-Check9467**, dont le [patch anglais](https://github.com/No-Check9467/FabStyle-English)
  a servi de liste de contrôle pour savoir quoi traduire. Aucun de ses textes ni de ses images n'est utilisé.
- FabStyle est (c) 2011 KOEI TECMO GAMES. Ce projet n'est pas affilié à eux ni à Nintendo.

Notre propre runtime de recompilation statique, qui un jour remplacera l'émulateur, est en développement.
restyle-3d est sous licence MIT ; aucune donnée du jeu ni aucun code généré n'est dans le dépôt.
