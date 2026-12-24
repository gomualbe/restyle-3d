FabStyle (Linux x64) v0.4.5

Free project, made in spare time. If you enjoy it: https://ko-fi.com/gomualbe

This release runs the game with the bundled Zakuro emulator (v0.2.33, MIT license, by fearkov,
https://github.com/fearkov/zakuro). FabStyle is an unofficial port of the game; the port code itself
is released under the MIT license.

REQUIREMENTS

- 64-bit PC (x86_64) with glibc 2.35 or later (Ubuntu 22.04, Debian 12, Fedora 36 or newer), a
  Vulkan or OpenGL driver, and the ALSA library (libasound2 on Debian and Ubuntu, alsa-lib elsewhere).
- Your own DECRYPTED Japanese dump of the game, product code CTR-P-AFVJ, as a .3ds or .cci file.
  Encrypted dumps are rejected. No game data is included in this package.
- Smooth movies need gcc or clang. If neither is there, FabStyle says so and you can skip.

LANGUAGES

English, German, Spanish, French, Italian and Brazilian Portuguese are part of this project and
included in the package: no download. At setup the text is written from your own dump into the data
folder: dialogue, menus, names, the glossary, text in pictures (buttons, labels, the title menu),
month names, and subtitles for the movies and voiced scenes. Japanese is the original
game. The translations other than English were made by machine and then corrected: if you find a
mistake, please report it on the project page.

FIRST RUN

1. Unzip the package (the unzip command keeps the programs executable) and run ./FabStyle.
   If it says "Permission denied": chmod +x FabStyle zakuro/zakuro python/bin/python3* recomp/3dsrecomp
2. Choose dump... and pick your .3ds or .cci file. The dump stays where it is: it is only checked.
3. Language screen: pick a language from the list, then press the button below it. Setup takes a few seconds.
4. Setup with a progress bar, then "Making movies smooth": FabStyle builds the game's code once
   (a few minutes) so cutscene movies play smoothly. You can skip it; the game still runs, and
   FabStyle asks again next time.
5. Play starts the game in Zakuro. The launcher comes back when you close the game window.

DATA FOLDER

~/.local/share/fabstyle/ ($XDG_DATA_HOME/fabstyle if that is set).
Portable mode: put a file named portable.txt next to FabStyle and everything is written to data/ there.
  config.ini                 settings and the dump path
  mods/0004000000071D00/     the chosen language's text, pictures and font
  recompiled/                smooth-movies build
  zakuro-appdata/            Zakuro's own settings for FabStyle (your other Zakuro settings are
                             not touched)
  user/savedata/             save data
  logs/                      launcher logs (recompile.log for the movie build)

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
Touch (bottom screen)       left mouse button
Menu / Pause / Fullscreen   Esc / F1 / F11        Home

Keys and buttons can be changed in Zakuro's menu (Esc).

TROUBLESHOOTING

The dump is rejected
  The file is encrypted, belongs to another game, or is a .cia. Use a decrypted .3ds or .cci.

Cutscene movies stutter
  The movie build was skipped or failed. Read logs/recompile.log in the data folder.

SUPPORT THE PROJECT

If you enjoy FabStyle, you can support its development: https://ko-fi.com/gomualbe

CREDITS AND LEGAL

Translations by the restyle-3d project, MIT license — https://github.com/gomualbe/restyle-3d

Zakuro by fearkov, MIT license (zakuro/LICENSE). 3dsrecomp by fearkov, MIT license. Font M PLUS Rounded 1c, SIL Open Font License 1.1.
Third-party components are listed in THIRD_PARTY_NOTICES.txt.

No game data is included; you provide your own decrypted dump. This port is MIT licensed.
FabStyle and related names are the property of their respective owners. This project is not
affiliated with, endorsed by, or sponsored by the rights holders.

Italiano (riassunto)

Servono un PC Linux a 64 bit (glibc 2.35 o successiva) e il proprio dump giapponese decrittato di
CTR-P-AFVJ (.3ds o .cci). Scompatta lo zip e avvia ./FabStyle. I filmati fluidi richiedono gcc o clang,
oppure puoi saltare. Il pacchetto non contiene dati di gioco.
Le traduzioni (italiano, inglese, tedesco, spagnolo, francese e portoghese) sono incluse, senza
download: dialoghi, menu, nomi, scritte nelle immagini e sottotitoli. Scegli Italiano dal menu a
tendina e premi il pulsante. La traduzione è automatica e poi corretta: se trovi errori, segnalali.
