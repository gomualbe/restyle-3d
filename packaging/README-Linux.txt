FabStyle (Linux x64) v0.5.0

Free project, made in spare time. If you enjoy it: https://ko-fi.com/gomualbe

The menu and the game are one program and one window. The game runs in the Zakuro emulator
(v0.2.33, MIT license, by fearkov, https://github.com/fearkov/zakuro), which is inside FabStyle.
FabStyle is an unofficial port of the game; the port code itself is released under the MIT license.

REQUIREMENTS

- 64-bit PC (x86_64) with glibc 2.35 or later (Ubuntu 22.04, Debian 12, Fedora 36 or newer), a
  Vulkan or OpenGL driver, and the ALSA library (libasound2 on Debian and Ubuntu, alsa-lib elsewhere).
- On an X11 desktop also libxkbcommon-x11 (libxkbcommon-x11-0 on Debian and Ubuntu). Most desktops
  have it already; without it FabStyle closes at once. Wayland doesn't need it.
- Your own DECRYPTED Japanese dump of the game, product code CTR-P-AFVJ, as a .3ds or .cci file.
  Encrypted dumps are rejected. No game data is included in this package.
- Nothing else: the C compiler for the smooth movies (Zig) is included.

LANGUAGES

English, German, Spanish, French, Italian and Brazilian Portuguese are part of this project and
included in the package: no download. At setup the text is written from your own dump into the data
folder: dialogue, menus, names, the glossary, text in pictures (buttons, labels, the title menu),
month names, and subtitles for the movies and voiced scenes. Japanese is the original
game. The translations other than English were made by machine and then corrected: if you find a
mistake, please report it on the project page.

FIRST RUN

1. AppImage: make the file executable (its Properties, or chmod +x) and open it.
   Zip: unzip it (the unzip command keeps the programs executable) and run ./FabStyle.
2. Choose the game... and pick your .3ds or .cci file. The dump stays where it is: it is only checked.
3. Language screen: pick one from the list. Setup takes a minute or two.
4. Setup with a progress bar, then "Smooth movies": FabStyle builds the game's code once
   (a few minutes) so cutscene movies play smoothly. You can skip it; the game still runs, and
   FabStyle asks again next time.
5. Play starts the game in the same window. Esc pauses it and brings the menu back.
6. To change language later, open the settings and choose another one; FabStyle sets it up again.

Coming from an older version: your saves, settings and setup are in the data folder and stay as
they are.

STEAM DECK

1. In desktop mode copy the AppImage and your dump to the Deck, make the AppImage executable and
   open it. Do the first setup there: choosing the dump needs the desktop's file window.
2. In Steam choose Add a Game > Add a Non-Steam Game and pick the AppImage. From then on it starts
   in gaming mode too. The touch screen works as the 3DS bottom screen.

DATA FOLDER

~/.local/share/fabstyle/ ($XDG_DATA_HOME/fabstyle if that is set).
Portable mode: put a file named portable.txt next to FabStyle or the AppImage and everything is written to data/ there.
  config.ini                 settings and the dump path
  mods/0004000000071D00/     the chosen language's text, pictures and font
  recompiled/                smooth-movies build
  zakuro-appdata/            screen, sound and control settings
  user/savedata/             save data
  states/                    saved states (F5 and the menu)
  logs/                      recompile.log, for the movie build

Deleting user/savedata/ deletes your saves: back it up first.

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

Keys and buttons can be changed on FabStyle's Controls page, also while the game is paused.

TROUBLESHOOTING

The AppImage does not open
  Systems without FUSE can run it with --appimage-extract-and-run, or use the zip.

The dump is rejected
  The file is encrypted, belongs to another game, or is a .cia. Use a decrypted .3ds or .cci.

Cutscene movies stutter
  The movie build was skipped or failed. Read logs/recompile.log in the data folder.

SUPPORT THE PROJECT

If you enjoy FabStyle, you can support its development: https://ko-fi.com/gomualbe

CREDITS AND LEGAL

Translations by the restyle-3d project, MIT license — https://github.com/gomualbe/restyle-3d

Zakuro by fearkov, MIT license. 3dsrecomp by fearkov, MIT license. Zig, MIT license (recomp/zig).
Font M PLUS Rounded 1c, SIL Open Font License 1.1.
Third-party components are listed in THIRD_PARTY_NOTICES.txt.

No game data is included; you provide your own decrypted dump. This port is MIT licensed.
FabStyle and related names are the property of their respective owners. This project is not
affiliated with, endorsed by, or sponsored by the rights holders.

Italiano (riassunto)

Servono un PC Linux a 64 bit (glibc 2.35 o successiva) e il proprio dump giapponese decrittato di
CTR-P-AFVJ (.3ds o .cci). Rendi eseguibile la AppImage e aprila, oppure scompatta lo zip e avvia
./FabStyle. Su Steam Deck fai la prima preparazione in modalità desktop, poi aggiungi la AppImage a
Steam come gioco non di Steam. Il compilatore per i filmati fluidi è incluso. Il pacchetto non contiene dati di gioco.
Le traduzioni (italiano, inglese, tedesco, spagnolo, francese e portoghese) sono incluse, senza
download: dialoghi, menu, nomi, scritte nelle immagini e sottotitoli. Scegli Italiano
dalla lista. La traduzione è automatica e poi corretta: se trovi errori, segnalali.
