# FabStyle in deiner Sprache, auf deinem PC, Mac und Steam Deck

[English](README.md) · **Deutsch** · [Español](README.es.md) · [Français](README.fr.md) · [Italiano](README.it.md) · [Português](README.pt.md)

[![Support on Ko-fi](https://img.shields.io/badge/Ko--fi-support%20the%20project-FF5E5B?logo=ko-fi&logoColor=white)](https://ko-fi.com/gomualbe)
[![Latest release](https://img.shields.io/github/v/release/gomualbe/restyle-3d?include_prereleases&label=download)](https://github.com/gomualbe/restyle-3d/releases)

**restyle-3d** bringt **FabStyle** (Nintendo 3DS, nur in Japan erschienen) auf Windows, macOS und Linux, auf Englisch, Deutsch, Spanisch, Französisch, Italienisch oder Portugiesisch. Nimm deine eigene Kopie des Spiels, öffne den Launcher, wähle eine Sprache und spiel los.

> **Gefällt dir das Projekt?** Es ist kostenlos und in meiner Freizeit entstanden. Ein Kaffee auf [Ko-fi](https://ko-fi.com/gomualbe) hält es am Laufen. Danke an unsere [Unterstützer](SUPPORTERS.md)!

## Das bekommst du

- **Das gesamte Spiel in sechs Sprachen** (Englisch, Deutsch, Spanisch, Französisch, Italienisch, brasilianisches Portugiesisch): Dialoge, Menüs, Namen, das Glossar, Schaltflächen und Beschriftungen, Monatsnamen.
- **Untertitel** in derselben Sprache bei Filmen und vertonten Szenen.
- **Ein-Klick-Einrichtung**: Der Launcher prüft deine Kopie und schreibt die Übersetzung. Mehr musst du nicht herunterladen.
- **Ein Fenster**: Menü, Einstellungen, Steuerung, Speicherzustände und das Spiel selbst, in deiner Sprache. Tastatur, Maus, Touch und Controller.
- **Flüssige Filme**: Der Spielcode wird einmalig für deinen Computer kompiliert (ein paar Minuten, optional).
- **Windows x64**, **macOS auf Apple Silicon** (macOS 12 oder neuer), **Linux x64** und **Steam Deck** (AppImage).
- Das japanische Original steht in derselben Liste.

Du brauchst deinen eigenen **entschlüsselten** Dump der japanischen Cartridge (CTR-P-AFVJ, `.3ds` oder `.cci`). Es werden keine Spieldaten mitgeliefert.

## Für Spieler

### Windows

1. Lade `FabStyle-v<version>-Windows-x64.zip` von der
   [Releases-Seite](https://github.com/gomualbe/restyle-3d/releases) herunter und entpacke es an einem beliebigen Ort.
2. Öffne `FabStyle.exe`.
3. Wähle deinen Dump und eine Sprache aus der Liste, bestätige und drücke **Spielen**.

Das war's. Steuerung und Fehlerbehebung stehen in `README.txt` im Zip.

### macOS (Apple Silicon)

1. Lade `FabStyle-v<version>-macOS-arm64.zip` von der
   [Releases-Seite](https://github.com/gomualbe/restyle-3d/releases) herunter und entpacke es.
2. FabStyle ist nicht notarisiert, deshalb blockiert macOS es beim ersten Mal. Führe im Terminal `xattr -dr com.apple.quarantine ` aus, gefolgt vom Pfad zu `FabStyle.app` (ziehe die App ins Fenster), oder nutze **Trotzdem öffnen** in den Systemeinstellungen > Datenschutz & Sicherheit.
3. Öffne `FabStyle.app` und befolge dieselben Schritte wie unter Windows.

Daten, Spielstände und Logs liegen in `~/Library/Application Support/FabStyle/`.

### Linux (x64) und Steam Deck

1. Lade `FabStyle-v<version>-Linux-x64.AppImage` von der
   [Releases-Seite](https://github.com/gomualbe/restyle-3d/releases) herunter und mache es ausführbar
   (Eigenschaften oder `chmod +x`).
2. Öffne es und befolge dieselben Schritte wie unter Windows.

Auf einem **Steam Deck** machst du das im Desktop-Modus, inklusive Einrichtung, und fügst dann das AppImage bei Steam als Nicht-Steam-Spiel hinzu: Ab dann startet es auch im Gaming-Modus.

Es benötigt glibc 2.35 oder neuer (SteamOS 3, Ubuntu 22.04, Debian 12, Fedora 36 oder neuer) und die ALSA-Bibliothek. Dieselben Dateien gibt es auch als Zip. Daten, Spielstände und Logs liegen in `~/.local/share/fabstyle/`. Die Linux-Version ist neu: Bitte melde Probleme.

### RecompLauncher

FabStyle kann auch über [RecompLauncher](https://recomplauncher.com) installiert werden: Jedes Paket enthält eine `recomplauncher.json`. Kreuze bei der Einrichtung eine Sprache an und lass **Flüssige Filme** aktiviert, damit deren Code gleich mitgebaut wird. „Spielen“ startet das Spiel direkt; die Einstellungen findest du auf der Seite des Spiels.

### Flüssige Filme

Nach der Einrichtung bietet FabStyle an, den Code des Spiels einmalig mit dem mitgelieferten
[3dsrecomp](https://github.com/fearkov/3dsrecomp) (MIT) zu bauen: etwa vier Minuten unter Windows (mit einem abgespeckten llvm-mingw-C-Compiler) oder eine Minute auf einem Mac (mit Apples Command Line Tools, deren Installation es anbietet). Unter Linux ist der Compiler ([Zig](https://ziglang.org)) enthalten.
Die Filme laufen danach etwa zehnmal schneller. Du kannst es überspringen; das Spiel läuft trotzdem.

## Versionen

| Version | Was ist neu |
|---------|------------|
| **v0.5.2** | Im Launcher kannst du das Projekt unterstützen: mit einem Ko-fi-Feld samt QR-Code. READMEs in sechs Sprachen. |
| v0.5.1 | RecompLauncher: „Spielen“ startet das Spiel direkt, Einstellungen und flüssige Filme befinden sich im Launcher, und das AppImage funktioniert damit. |
| v0.5.0 | Menü und Spiel in einem Fenster, Steuerungsseite, Speicherzustände, alles in deiner Sprache; AppImage für Linux und Steam Deck. |
| v0.4.5 | Deutsch, Spanisch, Französisch und brasilianisches Portugiesisch. |
| v0.4.1 | Italienisch, eine Sprachliste im Launcher, eine erste Linux-Version, Glossareinträge unter dem richtigen Buchstaben, rund hundert englische Korrekturen. |
| v0.4.0 | Unsere eigene englische Übersetzung, enthalten (kein Download, kein Patch von Drittanbietern), englische Untertitel, Monatsnamen, englisches Soundmenü. |
| v0.3.3 | macOS auf Apple Silicon. |
| v0.3.2 | Flüssige Filme werden nach der Einrichtung automatisch erstellt. |
| v0.3.1 | Erste stabile Version. |
| v0.3.0 | Erste spielbare Version, mit dem [Zakuro](https://github.com/fearkov/zakuro)-Emulator (v0.2.33, MIT). |

Alle Downloads: https://github.com/gomualbe/restyle-3d/releases

## Danksagung

- **[Zakuro](https://github.com/fearkov/zakuro)** von fearkov (MIT) führt das Spiel aus. v0.2.33 ist in
  unserem Programm enthalten, mit kleinen Patches von uns für die Untertitel und Menüs (`packaging/zakuro/`).
- **[3dsrecomp](https://github.com/fearkov/3dsrecomp)** von fearkov (MIT) erstellt den Code für die flüssigen Filme.
- **Der englische Text** wurde mit Claude übersetzt und von Hand korrigiert. Die Untertitel wurden aus
  dem Ton des Spiels mit whisper.cpp transkribiert und auf dieselbe Weise übersetzt.
- **Der italienische Text** wurde maschinell mit einem lokalen Qwen-Modell übersetzt, dann mit Claude und von
  Hand korrigiert. Er wurde nicht vollständig von einem Menschen gelesen: Wenn du einen Fehler findest, eröffne bitte ein Issue.
- **Die deutschen, spanischen, französischen und portugiesischen Texte** wurden aus unserem englischen Text mit Claude übersetzt, teilweise mit einem lokalen Qwen-Modell und Korrekturen von Claude, sinngemäß und passend zum Platz auf dem Bildschirm. Sie wurden ebenfalls nicht vollständig von einem Menschen gelesen: Korrekturen sind willkommen.
- **Danke an No-Check9467**, dessen [englischer Patch](https://github.com/No-Check9467/FabStyle-English)
  als Checkliste diente, was übersetzt werden musste. Kein Text oder Bild daraus wird verwendet.
- FabStyle ist (c) 2011 KOEI TECMO GAMES. Dieses Projekt steht in keiner Verbindung zu ihnen oder zu Nintendo.

Unsere eigene Laufzeitumgebung für die statische Rekompilierung, die eines Tages den Emulator ersetzen wird, befindet sich in Entwicklung.
restyle-3d steht unter der MIT-Lizenz; Spieldaten und generierter Code sind nicht im Repository.
