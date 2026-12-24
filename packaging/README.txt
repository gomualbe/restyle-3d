FabStyle (Windows) v0.5.0

Free project, made in spare time. If you enjoy it: https://ko-fi.com/gomualbe

The menu and the game are one program and one window. The game runs in the Zakuro emulator
(v0.2.33, MIT license, by fearkov, https://github.com/fearkov/zakuro), which is inside FabStyle.exe.
FabStyle is an unofficial port of the game; the port code itself is released under the MIT license.

REQUIREMENTS

- Windows 10 or 11, 64-bit.
- Your own DECRYPTED Japanese dump of the game, product code CTR-P-AFVJ, as a .3ds or .cci file.
  Encrypted dumps are rejected. No game data is included in this package.
- Disk space: the zip is about 110 MB and unpacks to about 400 MB. The data folder needs about
  40 MB (text, pictures and font a few MB, the movie build about 36 MB), plus your save data.

LANGUAGES

English, German, Spanish, French, Italian and Brazilian Portuguese are part of this project and
included in the package: no download. At setup the text is written from your own dump into the data
folder: dialogue, menus, names, the glossary, text in pictures (buttons, labels, the title menu),
month names, and subtitles for the movies and voiced scenes. Japanese is the original
game. The translations other than English were made by machine and then corrected: if you find a
mistake, please report it on the project page.

FIRST RUN

1. Start FabStyle.exe.
2. Choose the game... and pick your .3ds or .cci file. The dump stays where it is: nothing is copied,
   it is only checked.
3. Language screen: pick one from the list.
4. Setup screen with a progress bar; Cancel is available at any time. It takes a minute or two.
5. "Smooth movies" builds the game's code once (a few minutes). You can skip it; the game
   still runs, and FabStyle asks again next time.
6. Play starts the game in the same window. Esc pauses it and brings the menu back. To change
   language later, open the settings and choose another one; FabStyle sets it up again.

Coming from an older version: unzip this one anywhere and open it. Your saves, settings and setup
are in the data folder and stay as they are.

RECOMPLAUNCHER

The package contains recomplauncher.json, so RecompLauncher (https://recomplauncher.com) can install
and run FabStyle for you: it asks for your dump, offers the languages, runs the setup and starts FabStyle. In
that case RecompLauncher chooses the data folder.

DATA FOLDER AND PORTABLE MODE

The default data folder is %APPDATA%\FabStyle\ (type that path into the Explorer address bar).
Portable mode: put a file named portable.txt next to FabStyle.exe and everything is written to
<folder of FabStyle.exe>\data\.

Layout of the data folder:
  config.ini                 settings and the dump path
  prepared-0.4.5             setup done marker
  mods\0004000000071D00\     the chosen language's text, pictures and font
  recompiled\                smooth-movies build
  user\savedata\             save data
  states\                    saved states (F5 and the menu)
  zakuro-appdata\            screen, sound and control settings
  zakuro.log                 emulator log
  logs\                      recompile.log, for the movie build

Deleting user\savedata\ deletes your saves: back it up first.

DEFAULT CONTROLS

3DS button                  Keyboard              Controller
--------------------------- --------------------- ------------------------
A                           X                     right face button
B                           Z                     bottom face button
X                           S                     top face button
Y                           A                     left face button
L                           Q                     LB (L1)
R                           W                     RB (R1)
Start                       Enter                 Start
Select                      Backspace             Back
D-pad                       arrow keys            D-pad
Circle Pad                  I / J / K / L         left stick
Touch (bottom screen)       mouse or finger
Pause                       Esc                   Home
Save / load a state         F5 / F8
Full screen                 F11
Faster while held           Tab

Keys and buttons can be changed on FabStyle's Controls page, also while the game is paused. Xbox, PlayStation, Switch Pro and
most other controllers work.

TROUBLESHOOTING

The dump is rejected
  The file is encrypted, belongs to another game, or is a .cia. Use a decrypted .3ds or .cci of
  CTR-P-AFVJ.

"Your game dump was moved or deleted"
  The path in config.ini no longer points at the file. Choose it again.

Setup of a translation fails ("differs from the text it was translated from")
  Your dump is not the exact revision the translation was made for. Japanese still works.

The game closed with an error
  Open zakuro.log in the data folder and read the last lines.

Cutscene movies stutter or play slowly
  After setup FabStyle builds the game's code once for smooth movies (about four minutes, shown as
  "Smooth movies"). The compiler it needs is in the recomp folder. If you pressed Skip, or
  the build failed, movies are slower; FabStyle asks again the next time it starts. The build log
  is logs\recompile.log in the data folder.

Antivirus blocks the game
  Add an exception for the game folder.

SUPPORT THE PROJECT

If you enjoy FabStyle, you can support its development: https://ko-fi.com/gomualbe

CREDITS AND LEGAL

Translations by the restyle-3d project, MIT license — https://github.com/gomualbe/restyle-3d

Zakuro by fearkov, MIT license, and 3dsrecomp by fearkov, MIT license.
Font M PLUS Rounded 1c, SIL Open Font License 1.1, see fonts\OFL.txt.

No game data is included; you provide your own decrypted dump. This port is MIT licensed;
third-party components are listed in THIRD_PARTY_NOTICES.txt.

FabStyle and related names are the property of their respective owners. This project is not
affiliated with, endorsed by, or sponsored by the rights holders.

Italiano (riassunto)

Menu e gioco sono un solo programma e una sola finestra, con l'emulatore Zakuro dentro FabStyle.exe.
I salvataggi e le impostazioni delle versioni precedenti restano al loro posto.
Filmati fluidi: dopo la preparazione FabStyle compila da solo il codice del gioco, una volta (circa 4 minuti).
Serve il proprio dump giapponese decrittato di CTR-P-AFVJ (.3ds o .cci).
Il pacchetto non contiene dati di gioco.
Le traduzioni (italiano, inglese, tedesco, spagnolo, francese e portoghese) sono incluse, senza
download: dialoghi, menu, nomi, scritte nelle immagini e sottotitoli. Scegli Italiano
dalla lista. La traduzione è automatica e poi corretta: se trovi errori, segnalali.
La documentazione completa è in inglese qui sopra.
