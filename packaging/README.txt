FabStyle (Windows) v0.3.3

This release runs the game with the bundled Zakuro emulator (v0.2.33, MIT license, by fearkov,
https://github.com/fearkov/zakuro). Our own static recompilation runtime is still in development and
is not used yet; it will replace Zakuro in a later release. FabStyle is an unofficial port of the
game; the port code itself is released under the MIT license.

REQUIREMENTS

- Windows 10 or 11, 64-bit.
- Your own DECRYPTED Japanese dump of the game, product code CTR-P-AFVJ, as a .3ds or .cci file.
  Encrypted dumps are rejected. No game data is included in this package.
- English patch (optional): FabStyle-English v0.9.5-beta, a 338 MB download from the author's GitHub
  release page. It is not included in the package.
- Disk space: the zip is about 106 MB and unpacks to about 390 MB. The data folder can grow up to
  about 440 MB with the English patch installed (the mods are about 380 MB, the movie build about
  36 MB), plus your save data.

FIRST RUN

1. Start FabStyle.exe.
2. Choose dump... and pick your .3ds or .cci file. The dump stays where it is: nothing is copied,
   it is only checked.
3. Language screen. Pick one of these:
     - Download English patch (a 338 MB download from the author's GitHub release)
     - Use a patch zip you already have
     - Use an extracted patch folder
     - Play in Japanese (no download)
4. Setup screen with a progress bar; Cancel is available at any time. A few seconds for Japanese,
   a few seconds for a local patch, and as long as your connection needs for the download.
5. Ready to play screen: Play starts the game in Zakuro, plus Settings, About and Quit. The window
   mode and scale you set in the launcher settings are passed on to Zakuro. The launcher comes back
   when you close the game window. To change language later, open Settings and choose the other
   language; the launcher sets it up again.

RECOMPLAUNCHER

The package contains recomplauncher.json, so RecompLauncher (https://recomplauncher.com) can install
and run FabStyle for you: it asks for your dump, offers the English option (with a link to the patch
license at https://github.com/No-Check9467/FabStyle-English), runs the setup and starts Zakuro. In
that case RecompLauncher chooses the data folder.

DATA FOLDER AND PORTABLE MODE

The default data folder is %APPDATA%\FabStyle\ (type that path into the Explorer address bar).
Portable mode: put a file named portable.txt next to FabStyle.exe and everything is written to
<folder of FabStyle.exe>\data\.

Layout of the data folder:
  config.ini                 settings and the dump path
  prepared-0.3.0             setup done marker
  mods\0004000000071D00\     English patch, if installed
  user\savedata\             save data
  zakuro.log                 emulator log
  logs\                      launcher logs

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
Touch (bottom screen)       left mouse button
Menu / Pause / Fullscreen   Esc / F1 / F11        Home

Keys and buttons can be changed in Zakuro's menu (Esc). Xbox, PlayStation, Switch Pro and most
other controllers work.

TROUBLESHOOTING

The dump is rejected
  The file is encrypted, belongs to another game, or is a .cia. Use a decrypted .3ds or .cci of
  CTR-P-AFVJ.

"Your game dump was moved or deleted"
  The path in config.ini no longer points at the file. Choose it again.

The English download failed
  Check your internet connection, or point the launcher at a local zip.

The game closed with an error
  Open zakuro.log in the data folder and read the last lines.

Cutscene movies stutter or play slowly
  After setup FabStyle builds the game's code once for smooth movies (about four minutes, shown as
  "Making movies smooth"). The compiler it needs is in the recomp folder. If you pressed Skip, or
  the build failed, movies are slower; FabStyle asks again the next time it starts. The build log
  is logs\recompile.log in the data folder.

Antivirus blocks the game
  Add an exception for the game folder.

SUPPORT THE PROJECT

If you enjoy FabStyle, you can support its development: https://ko-fi.com/gomualbe

CREDITS AND LEGAL

English translation by No-Check9467 — https://github.com/No-Check9467/FabStyle-English
English patch (v0.9.5-beta): https://github.com/No-Check9467/FabStyle-English/releases/tag/v0.9.5-beta

The patch is not included in this package; the launcher downloads it from the author's release only
when you choose it.

Zakuro by fearkov, MIT license, see zakuro\LICENSE.
Font M PLUS Rounded 1c, SIL Open Font License 1.1, see fonts\OFL.txt.

No game data is included; you provide your own decrypted dump. This port is MIT licensed;
third-party components are listed in THIRD_PARTY_NOTICES.txt.

FabStyle and related names are the property of their respective owners. This project is not
affiliated with, endorsed by, or sponsored by the rights holders.

Italiano (riassunto)

La v0.3.3 usa l'emulatore Zakuro incluso nel pacchetto.
Filmati fluidi: dopo la preparazione FabStyle compila da solo il codice del gioco, una volta (circa 4 minuti).
Serve il proprio dump giapponese decrittato di CTR-P-AFVJ (.3ds o .cci).
Il pacchetto non contiene dati di gioco.
La patch inglese viene scaricata dall'autore solo se la scegli, oppure indichi una copia locale.
La documentazione completa è in inglese qui sopra.
