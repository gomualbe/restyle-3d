FabStyle (macOS, Apple Silicon) v0.3.3

This release runs the game with the bundled Zakuro emulator (v0.2.33, MIT license, by fearkov,
https://github.com/fearkov/zakuro). FabStyle is an unofficial port of the game; the port code itself
is released under the MIT license.

REQUIREMENTS

- A Mac with Apple Silicon (M1 or later), macOS 12 or later.
- Your own DECRYPTED Japanese dump of the game, product code CTR-P-AFVJ, as a .3ds or .cci file.
  Encrypted dumps are rejected. No game data is included in this package.
- English patch (optional): FabStyle-English v0.9.5-beta, a 338 MB download from the author's GitHub
  release page. It is not included in the package.
- Smooth movies need Apple's free compiler tools (Command Line Tools). If they are missing,
  FabStyle offers to install them, or you can skip.

FIRST OPEN

FabStyle is not notarized by Apple, so macOS blocks it the first time. After unzipping, open
Terminal, type  xattr -dr com.apple.quarantine  followed by a space, drag FabStyle.app into the
Terminal window and press Return. Then open FabStyle.app normally.
Or: double-click FabStyle.app, close the warning, then go to System Settings > Privacy & Security
and press Open Anyway near the bottom (it shows up only right after a blocked attempt).

FIRST RUN

1. Open FabStyle.app.
2. Choose dump... and pick your .3ds or .cci file. The dump stays where it is: it is only checked.
3. Language screen: download the English patch, use a patch zip or folder you already have, or
   play in Japanese.
4. Setup with a progress bar, then "Making movies smooth": FabStyle builds the game's code once
   (about a minute) so cutscene movies play smoothly. You can skip it; the game still runs, and
   FabStyle asks again next time.
5. Play starts the game in Zakuro. The launcher comes back when you close the game window.

DATA FOLDER

~/Library/Application Support/FabStyle/ (in Finder: Go > Go to Folder..., paste the path).
  config.ini                 settings and the dump path
  mods/0004000000071D00/     English patch, if installed
  recompiled/                smooth-movies build
  zakuro-home/               Zakuro's own settings for FabStyle (your other Zakuro settings are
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
Start                       Enter (Return)        Start
Select                      Backspace (Delete)    Back
D-pad                       arrow keys            D-pad
Circle Pad                  I / J / K / L         left stick
Touch (bottom screen)       mouse / trackpad click
Menu / Pause / Fullscreen   Esc / F1 / F11        Home

Keys and buttons can be changed in Zakuro's menu (Esc).

TROUBLESHOOTING

"FabStyle" or "Zakuro" cannot be opened / is damaged
  The quarantine flag is still set: run the xattr command from FIRST OPEN on FabStyle.app.

The dump is rejected
  The file is encrypted, belongs to another game, or is a .cia. Use a decrypted .3ds or .cci.

Cutscene movies stutter
  The movie build was skipped or failed. Read logs/recompile.log in the data folder.

SUPPORT THE PROJECT

If you enjoy FabStyle, you can support its development: https://ko-fi.com/gomualbe

CREDITS AND LEGAL

English translation by No-Check9467 — https://github.com/No-Check9467/FabStyle-English
The patch is not included in this package; the launcher downloads it from the author's release only
when you choose it.

Zakuro by fearkov, MIT license (FabStyle.app/Contents/Resources/zakuro/LICENSE); it uses MoltenVK
(Apache-2.0). 3dsrecomp by fearkov, MIT license. Font M PLUS Rounded 1c, SIL Open Font License 1.1.
Third-party components are listed in THIRD_PARTY_NOTICES.txt.

No game data is included; you provide your own decrypted dump. This port is MIT licensed.
FabStyle and related names are the property of their respective owners. This project is not
affiliated with, endorsed by, or sponsored by the rights holders.

Italiano (riassunto)

Serve un Mac Apple Silicon con macOS 12 o successivo e il proprio dump giapponese decrittato di
CTR-P-AFVJ (.3ds o .cci). Al primo avvio togli il blocco di macOS con il comando xattr descritto
sopra (FIRST OPEN). I filmati fluidi richiedono gli strumenti di compilazione di Apple: FabStyle
propone di installarli, oppure puoi saltare. Il pacchetto non contiene dati di gioco.
