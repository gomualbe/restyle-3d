FabStyle (Windows) v0.4.0

Free project, made in spare time. If you enjoy it: https://ko-fi.com/gomualbe

This release runs the game with the bundled Zakuro emulator (v0.2.33, MIT license, by fearkov,
https://github.com/fearkov/zakuro). Our own static recompilation runtime is still in development and
is not used yet; it will replace Zakuro in a later release. FabStyle is an unofficial port of the
game; the port code itself is released under the MIT license.

REQUIREMENTS

- Windows 10 or 11, 64-bit.
- Your own DECRYPTED Japanese dump of the game, product code CTR-P-AFVJ, as a .3ds or .cci file.
  Encrypted dumps are rejected. No game data is included in this package.
- Disk space: the zip is about 106 MB and unpacks to about 390 MB. The data folder needs about
  40 MB (English text and font about 3 MB, the movie build about 36 MB), plus your save data.

ENGLISH

The English translation is part of this project and included in the package: no download. At setup
it is written from your own dump into the data folder. What is in English: all dialogue and menu
text, character names and titles. Not yet: text drawn as pictures (buttons such as Skip/OK/Yes/No,
the title menu, some tabs), and cutscenes have no subtitles. These come in later releases.

FIRST RUN

1. Start FabStyle.exe.
2. Choose dump... and pick your .3ds or .cci file. The dump stays where it is: nothing is copied,
   it is only checked.
3. Language screen: Play in English or Play in Japanese.
4. Setup screen with a progress bar; Cancel is available at any time. It takes a few seconds.
5. Ready to play screen: Play starts the game in Zakuro, plus Settings, About and Quit. The window
   mode and scale you set in the launcher settings are passed on to Zakuro. The launcher comes back
   when you close the game window. To change language later, open Settings and choose the other
   language; the launcher sets it up again.

RECOMPLAUNCHER

The package contains recomplauncher.json, so RecompLauncher (https://recomplauncher.com) can install
and run FabStyle for you: it asks for your dump, offers the English option, runs the setup and starts Zakuro. In
that case RecompLauncher chooses the data folder.

DATA FOLDER AND PORTABLE MODE

The default data folder is %APPDATA%\FabStyle\ (type that path into the Explorer address bar).
Portable mode: put a file named portable.txt next to FabStyle.exe and everything is written to
<folder of FabStyle.exe>\data\.

Layout of the data folder:
  config.ini                 settings and the dump path
  prepared-0.4.0             setup done marker
  mods\0004000000071D00\     English text and font, if English is chosen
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

English setup fails ("differs from the text it was translated from")
  Your dump is not the exact revision the translation was made for. Japanese still works.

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

English translation by the restyle-3d project, MIT license — https://github.com/gomualbe/restyle-3d

Zakuro by fearkov, MIT license, see zakuro\LICENSE.
Font M PLUS Rounded 1c, SIL Open Font License 1.1, see fonts\OFL.txt.

No game data is included; you provide your own decrypted dump. This port is MIT licensed;
third-party components are listed in THIRD_PARTY_NOTICES.txt.

FabStyle and related names are the property of their respective owners. This project is not
affiliated with, endorsed by, or sponsored by the rights holders.

Italiano (riassunto)

La v0.4.0 usa l'emulatore Zakuro incluso nel pacchetto.
Filmati fluidi: dopo la preparazione FabStyle compila da solo il codice del gioco, una volta (circa 4 minuti).
Serve il proprio dump giapponese decrittato di CTR-P-AFVJ (.3ds o .cci).
Il pacchetto non contiene dati di gioco.
La traduzione inglese è inclusa, senza download: dialoghi, menu e nomi. Pulsanti disegnati e sottotitoli
dei filmati arriveranno in seguito.
La documentazione completa è in inglese qui sopra.
