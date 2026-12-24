FabStyle (macOS, Apple Silicon) v0.5.0

Free project, made in spare time. If you enjoy it: https://ko-fi.com/gomualbe

The menu and the game are one program and one window. The game runs in the Zakuro emulator
(v0.2.33, MIT license, by fearkov, https://github.com/fearkov/zakuro), which is inside FabStyle.
FabStyle is an unofficial port of the game; the port code itself is released under the MIT license.

REQUIREMENTS

- A Mac with Apple Silicon (M1 or later), macOS 12 or later.
- Your own DECRYPTED Japanese dump of the game, product code CTR-P-AFVJ, as a .3ds or .cci file.
  Encrypted dumps are rejected. No game data is included in this package.
- Smooth movies need Apple's free compiler tools (Command Line Tools). If they are missing,
  FabStyle offers to install them, or you can skip.

LANGUAGES

English, German, Spanish, French, Italian and Brazilian Portuguese are part of this project and
included in the package: no download. At setup the text is written from your own dump into the data
folder: dialogue, menus, names, the glossary, text in pictures (buttons, labels, the title menu),
month names, and subtitles for the movies and voiced scenes. Japanese is the original
game. The translations other than English were made by machine and then corrected: if you find a
mistake, please report it on the project page.

FIRST OPEN

FabStyle is not notarized by Apple, so macOS blocks it the first time. After unzipping, open
Terminal, type  xattr -dr com.apple.quarantine  followed by a space, drag FabStyle.app into the
Terminal window and press Return. Then open FabStyle.app normally.
Or: double-click FabStyle.app, close the warning, then go to System Settings > Privacy & Security
and press Open Anyway near the bottom (it shows up only right after a blocked attempt).

FIRST RUN

1. Open FabStyle.app.
2. Choose the game... and pick your .3ds or .cci file. The dump stays where it is: it is only checked.
3. Language screen: pick one from the list. Setup takes a minute or two.
4. Setup with a progress bar, then "Smooth movies": FabStyle builds the game's code once
   (about a minute) so cutscene movies play smoothly. You can skip it; the game still runs, and
   FabStyle asks again next time.
5. Play starts the game in the same window. Esc pauses it and brings the menu back.
6. To change language later, open the settings and choose another one; FabStyle sets it up again.

Coming from an older version: your saves, settings and setup are in the data folder and stay as
they are.

DATA FOLDER

~/Library/Application Support/FabStyle/ (in Finder: Go > Go to Folder..., paste the path).
  config.ini                 settings and the dump path
  mods/0004000000071D00/     the chosen language's text, pictures and font
  recompiled/                smooth-movies build
  zakuro-home/               screen, sound and control settings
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

"FabStyle" cannot be opened / is damaged
  The quarantine flag is still set: run the xattr command from FIRST OPEN on FabStyle.app.

The dump is rejected
  The file is encrypted, belongs to another game, or is a .cia. Use a decrypted .3ds or .cci.

Cutscene movies stutter
  The movie build was skipped or failed. Read logs/recompile.log in the data folder.

SUPPORT THE PROJECT

If you enjoy FabStyle, you can support its development: https://ko-fi.com/gomualbe

CREDITS AND LEGAL

Translations by the restyle-3d project, MIT license — https://github.com/gomualbe/restyle-3d

Zakuro by fearkov, MIT license; it uses MoltenVK (Apache-2.0). 3dsrecomp by fearkov, MIT license. Font M PLUS Rounded 1c, SIL Open Font License 1.1.
Third-party components are listed in THIRD_PARTY_NOTICES.txt.

No game data is included; you provide your own decrypted dump. This port is MIT licensed.
FabStyle and related names are the property of their respective owners. This project is not
affiliated with, endorsed by, or sponsored by the rights holders.

Italiano (riassunto)

Serve un Mac Apple Silicon con macOS 12 o successivo e il proprio dump giapponese decrittato di
CTR-P-AFVJ (.3ds o .cci). Al primo avvio togli il blocco di macOS con il comando xattr descritto
sopra (FIRST OPEN). I filmati fluidi richiedono gli strumenti di compilazione di Apple: FabStyle
propone di installarli, oppure puoi saltare. Il pacchetto non contiene dati di gioco.
Le traduzioni (italiano, inglese, tedesco, spagnolo, francese e portoghese) sono incluse, senza
download: dialoghi, menu, nomi, scritte nelle immagini e sottotitoli. Scegli Italiano
dalla lista. La traduzione è automatica e poi corretta: se trovi errori, segnalali.
