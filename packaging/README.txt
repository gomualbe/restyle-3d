FabStyle (Windows, technical preview v0.1.0-preview)

Status: this build is a technical preview. The game boots to the first system call and then
stops with the message "Not playable yet". Kernel/services, graphics and audio come in later
releases. This is an unofficial port: a static recompilation of the Nintendo 3DS game FabStyle,
MIT licensed (the port code only).

REQUIREMENTS

System
- Windows 10 or Windows 11, 64-bit (x64).

Game data (required)
- You must provide your own DECRYPTED Japanese dump of the game.
- Product code: CTR-P-AFVJ.
- The dump must be a .3ds, .cci or .cia file.
- Encrypted dumps are rejected.
- No game data is included in this package.

English patch (optional)
- FabStyle-English v0.9.5-beta.
- Download size: 338 MB.
- It is not included in the package.

Disk space
- The package zip is about 104 MB.
- Unpacked, it takes about 392 MB.
- The data folder (game assets and build cache) needs more space: about 1.5 GB after the first build (assets about 1 GB, mods about 380 MB, build cache about 70 MB).
- Total disk space needed: about 2 GB (plus the 104 MB zip if you keep it).

Storage location
- Keep the game folder on a drive with free space.
- The first run builds the game on your PC.

FIRST RUN

1. Start FabStyle.exe. The first-run wizard opens.

2. Choose your decrypted Japanese dump (.3ds, .cci or .cia). The wizard imports the game
   assets. Expected time: a few seconds to one minute.

3. English patch (optional): either download it from the patch author's release (338 MB; the
   wizard asks your consent first), or choose a local .zip or folder you already have, or skip
   it. Installing from a local copy takes just a few seconds; downloading the 338 MB patch first
   takes as long as your connection needs.

4. The wizard builds the game on your PC with the bundled toolchain. Progress is shown in the
   window. Expected time: under a minute on the development PC; slower PCs take longer. The build log is in the data folder at logs\build.log.

5. When the build finishes, the launcher shows a Play button. Press Play to start the game. You should
   reach the "Not playable yet" message (technical preview).


DATA FOLDER AND PORTABLE MODE

Default data folder: %APPDATA%\FabStyle\
Type that path into the Windows Explorer address bar to open it.

Portable mode: put a file named portable.txt next to FabStyle.exe.
With portable.txt present, the data folder becomes <folder of FabStyle.exe>\data\.
Portable mode keeps everything in the game folder.

Layout of the data folder:
  assets\                  imported game assets
  mods\0004000000071D00\   the English patch files, if installed
  cache\<variant>\         the built game per language variant (cache\jp, cache\en)
  config.ini               settings
  saves\                   save data
  logs\                    logs; the build log is logs\build.log

Deleting saves\ deletes your save data: back it up first.

DEFAULT CONTROLS

3DS button                     Keyboard                 Controller
-----------------------------  -----------------------  ---------------------------------------
Circle Pad                     WASD                     left stick
D-pad                          arrow keys               D-pad
A / B / X / Y                  L / K / I / J            face buttons by position
(3DS positions right, bottom,                           (east / south / north / west = A / B /
top, left)                                              X / Y), or by label (see the settings)
L / R                          Q / E                    left and right shoulder buttons
Start                          Enter                    Start (Options on PlayStation)
Select                         Backspace                Back (Share on PlayStation)
Touch (bottom screen)          left mouse button        right stick moves a touch cursor,
                                                        right stick press taps; DualSense
                                                        touchpad maps to the bottom screen

Xbox-style and PlayStation controllers are supported and can be plugged in or removed while
the game runs.

SETTINGS AND LANGUAGE

- Open the settings overlay with Esc, F1, the Guide button, or the PlayStation button on a
  controller, or by holding Select and Start together for 1 second.
- The game pauses while the settings overlay is open.
- Language: choose English or Japanese in the settings. Changing it rebuilds the game through
  the launcher, so a build progress window appears and may take a while.
- Settings are saved in config.ini in the data folder.

TROUBLESHOOTING

The dump is rejected
Your dump is encrypted. Use a decrypted .3ds, .cci or .cia of CTR-P-AFVJ (Japanese);
encrypted NCCH images are not supported.

Antivirus blocks or removes the build tools
On the first run the game compiles itself with the bundled toolchain (clang, lld, libc++),
and some antivirus programs block this. Add an exception for the game folder and the data
folder, or run the build again after the antivirus allows it.

Not enough disk space
The build needs free space on the drive that holds the data folder. See REQUIREMENTS for
sizes, and make sure there is enough free space before the first run.

Something failed
Open logs\build.log in the data folder (portable mode: data\logs\build.log) and check the last
lines.

The game says "Not playable yet"
This is expected in this technical preview.

CREDITS AND LEGAL

English translation by No-Check9467 — https://github.com/No-Check9467/FabStyle-English
English patch (v0.9.5-beta): https://github.com/No-Check9467/FabStyle-English/releases/tag/v0.9.5-beta

The English patch is not included in this package. The launcher downloads it from the author's
release only with your consent, or you choose a local copy.

No game data is included in this package. You provide your own decrypted dump.

This port is MIT licensed. Third-party components and their licenses are listed in
THIRD_PARTY_NOTICES.txt in the game folder.

FabStyle and related names are the property of their respective owners. This project is not
affiliated with, endorsed by, or sponsored by the rights holders.

Italiano (riassunto)

Questo pacchetto è una technical preview (v0.1.0-preview): il gioco si arresta con il messaggio
"Not playable yet".
Occorre possedere il proprio dump giapponese decrittato di CTR-P-AFVJ, in formato .3ds, .cci o .cia.
Il pacchetto non contiene alcun dato di gioco.
La patch inglese (v0.9.5-beta, 338 MB) viene scaricata dall'autore solo con il tuo consenso
esplicito; in alternativa puoi indicare una copia locale già presente.
La documentazione completa è disponibile in inglese nelle sezioni precedenti.
