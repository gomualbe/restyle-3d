# FabStyle v0.3.0: playable release on Zakuro, RecompLauncher support, launcher restyle

## Why

Our own runtime is not playable yet (M2: kernel services, no graphics). Zakuro (MIT, HLE 3DS
runtime, fearkov/zakuro) already runs FabStyle, English patch included, once the patch's movies
are repacked (moflex fix, merged). The user wants a playable release now, listed in
RecompLauncher, and a nicer-looking launcher. Our runtime stays in development and replaces
Zakuro later.

## Goals

- A portable Windows x64 zip, `FabStyle-v0.3.0-Windows-x64.zip`, that plays the game through Zakuro.
- RecompLauncher support: `recomplauncher.json` at the top of the zip, following
  docs/DEVELOPERS.md of elripalda/RecompLauncher (prepare step, English patch as an opt-in tick).
- The standalone `FabStyle.exe` wizard keeps working for players who download from GitHub.
- A restyled launcher (look below).

## Non-goals

- No Linux/macOS builds in this release.
- No shipping of our recompiled runtime, the toolchain or the SDK in this release.
- No game data, no English patch content in the zip (the patch is downloaded on request).

## Approach (chosen by the user: "Prima versione con Zakuro")

Alternatives considered: technical preview of our runtime (not playable), or wait.

## Design

Package layout (zip top level):
- `FabStyle.exe` (our launcher), `zakuro/zakuro.exe` + `zakuro/LICENSE` (Zakuro v0.2.33
  Windows build, fetched by `scripts/fetch_deps.py` with a pinned SHA-256),
  `python/` (embedded Python + `fabstyle_tools`), `recomplauncher.json`, `README.txt`,
  `LICENSE.txt`, `THIRD_PARTY_NOTICES.txt` (adds Zakuro). No `toolchain/`, no `sdk/`.

New CLI `python -I -m fabstyle_tools.build prepare --rom R --data D [--english | --patch-from Z]`:
- checks the dump (decrypted, title 0004000000071D00); on a bad dump prints
  `wrong-input game <reason>` as the last line and exits non-zero;
- with `--english`/`--patch-from` installs the patch into `D/mods/0004000000071D00`
  (existing `run_patch`, movie fix included);
- writes `D/prepared-0.3.0`. JSON progress lines as today.

Play = `zakuro/zakuro.exe <rom> --data <D>` (saves in `D/user/savedata`, Zakuro's mods folder
is the same layout the patch tool writes).

`recomplauncher.json`: input `game` (.3ds/.cci, decrypted Japanese CTR-P-AFVJ, no `dumps`
values since none are verifiable); `prepare` runs `python/python.exe -I -m fabstyle_tools.build
prepare --rom {input:game} --data {data}`, `done: ["{data}/prepared-0.3.0"]`; option `english`
(args `--english`, `license` = the patch's GitHub page, so the tick starts off and ticking is the
player agreeing to the 338 MB download); `start` runs `zakuro/zakuro.exe {input:game} --data
{data}`; `saves: ["{data}/user/savedata"]`; `exit_codes` `"0": "ok"`.

Standalone wizard (FabStyle.exe): Dump -> Language (English download / local zip / Japanese)
-> Preparing -> Ready (Play / Settings / About). It runs the same `prepare` command and plays with
Zakuro; data folder and ROM path in `config.ini` as today. The import+recompile commands stay in
the repo for development, unused by this release.

Look (my call, correctable): a custom Dear ImGui theme with an original style, no game art:
soft plum/pink palette on a dark base, rounded cards and buttons, a bundled OFL font
(M PLUS Rounded 1c, which also covers Japanese), a step header (1 Dump, 2 Language, 3 Play),
centered layout, a larger progress bar with MB and percent.

## Release

Local `scripts/package.py` builds the zip; `scripts/check_package.py` checks it. A GitHub release
`v0.3.0` (tag + zip) is published only after the user says so; then the user submits the repo at
recomplauncher.com/submit with their developer account.

## Left to the builder

Exact colors and spacing, wording of the screens, how Settings maps to Zakuro flags
(`--scale`, `--fullscreen`, `--renderer`).

## Code rules

qwen (local) writes the code and tests; hand fixes minimal and disclosed; Opus reviews.
