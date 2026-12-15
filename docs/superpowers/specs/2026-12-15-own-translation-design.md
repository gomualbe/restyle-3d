# Our own English translation (v0.4.0) — design

## Intent

Replace the No-Check9467 English patch with an English translation made in this project: the game's
texts, its images with Japanese lettering, and subtitles for the cutscene movies. Why: fewer outside
dependencies (no 338 MB download from another project's release, no patch license to carry), a
lighter install (about 380 MB less on the player's disk), and a translation we can fix and extend
ourselves, later into other languages through pull requests.

## Goals

- The English option of the launcher and of RecompLauncher builds the English game from the
  player's own dump and data shipped in our repo: no download, no outside patch.
- All texts in `romfs/Msg/*.dat` (147 files), the strings in `romfs/GameData/*.bin` and in the
  layout archives (`.arc`) that the game shows, in English.
- The images with Japanese lettering (the 62 `.g1t` textures the old patch touched are the
  starting list: menus, titles, results, Event3D, shop, salon...) redrawn with English lettering.
- English subtitles under the 20 cutscene movies (`romfs/Movie/*.moflex`), drawn by Zakuro.
- Japanese stays available exactly as today.
- After the English translation is done: a guide for contributing other languages by pull request.

## Non-goals

- No use of the No-Check9467 patch in any form: not as a download option, not as a source for
  text, images or timings, not as a reference to copy from. Its files in the local `mods/` folder
  are not read by any new tool. The launcher drops its download and local-zip options.
- No re-encoding of the movies (there is no free Mobiclip encoder).
- No other language in v0.4.0.

## Anti-goals

- Game data in the repo. The repo holds only our English: Japanese source text, decoded images and
  extracted audio stay in git-ignored work folders on the developer's machine. Everything the game
  needs is rebuilt at prepare time from the player's dump plus our data.
- Labels pasted over images: the last resort, only for an image where redrawing fails, and listed
  as such.

## Constraints

- MIT for our code and data; fonts OFL; no GPL code or tools linked or shipped.
- The local model (qwen via houtini-lm) writes the code, the tests and the translations; Claude
  reviews and keeps hand fixes minimal and disclosed; Opus reviews the branch.
- Paths with spaces and non-ASCII characters keep working; the dump is never copied.
- Zakuro stays the runtime (v0.3.0 setup), now with subtitle support.

## What we found (2026-12-15)

- English ASCII text in `Msg/*.dat` already displays without any code patch: the game draws it in
  a fixed-width cell, wide but readable. Narrower spacing is a later improvement, not a blocker.
- `Msg/*.dat`: a u16 count, u16 offsets, then Shift-JIS strings with control codes (0x1B sequences,
  0x05 separators). The full format is the builder's to pin down from the dumps.
- The title menu buttons (つづきから, はじめから, ...) and the Skip button are images.
- Zakuro (MIT, Rust) draws its menus with egui over the game, has a filesystem service where the
  game opens `Movie/*.moflex`, and a Y2R service the game uses to convert each video frame: enough
  to know which movie plays and at which frame.

## Approaches

- Subtitles. A: a "subtitles for mods" feature in Zakuro, drawn with egui; offered to fearkov as a
  pull request and, in parallel, built from our fork so we can ship before it is merged.
  B: a 3dsrecomp override that writes the text into the video frames in guest memory; needs every
  player to recompile (C compiler, ~10 minutes) and hooks fragile game code. C: re-encode the
  movies; impossible without a Mobiclip encoder. **Picked: A, proposal and fork in parallel.**
- Images. Redraw: decode each texture, erase the Japanese lettering by filling from the
  surrounding background, draw English with an OFL font, re-encode; recipe applied at prepare time.
  Overlay labels: kept only as the last resort. **Picked: redraw.**
- Translation source. Our own, from the Japanese text, by qwen with a glossary, reviewed. **Picked.**

## Design

### Data in the repo

`translations/en/` (English only, no Japanese):

- `msg/msgsecNNN.json`: per string index, the English text plus a short hash of the Japanese
  source it translates (so a changed dump or a misaligned index is detected at prepare time).
- `gamedata/<file>.json` and `layout/<archive>/<file>.json`: same idea per record or string.
- `images/<texture path>.json`: the redraw recipe per texture (and per sub-image): rectangles to
  erase and how (flat colour sampled from the original at prepare time, or a gradient between two
  sampled edges), then text items (string, font, size, colour, outline, alignment, box).
- `subtitles/<movie name>.srt`: standard SRT, timed to the movie's own frames.
- `glossary.json`: fixed English names for characters, shops, brands, fashion terms, UI verbs.

### Prepare (Python, `fabstyle_tools`)

`prepare --english` stops downloading. It reads the needed files from the dump, checks each source
hash, rebuilds `Msg/*.dat`, the GameData tables, the layout archives and the textures with our
data, writes them into `{data}/mods/0004000000071D00/romfs/`, and copies the subtitle files where
Zakuro reads them (see below). Marker `prepared-0.4.0`. A hash mismatch fails the prepare with a
clear message (exit 1), never a half-English game. `--patch-from` and the download code go away.

New modules (names are the builder's): a Shift-JIS message codec, GameData and layout string
tables, an `.arc` reader/writer, a `.g1t` reader/writer with the 3DS texture formats it meets
(ETC1, ETC1A4 and the plain RGB/RGBA ones), an image redraw step (Pillow is acceptable if its
license and size fit the packaged Python; otherwise our own small raster code), and the font.

### Developer tools (not shipped)

- extract: dump → work folder with Japanese strings (JSON), decoded images (PNG) and movie audio
  (WAV, from the moflex audio track).
- translate: batches of strings plus the glossary to qwen; writes the English JSON; marks strings
  over the box width the game allows.
- images: Claude looks at each decoded texture, writes its recipe, and checks a rendered preview.
- subtitles: the movies' Japanese speech transcribed with a local speech recognizer (whisper.cpp,
  MIT) and on-screen Japanese text read from frames, then translated by qwen into SRT.

### Zakuro subtitles (fork `gomualbe/zakuro`, PR to `fearkov/zakuro`)

When the game opens a romfs file whose path ends in `.moflex`, Zakuro looks for
`mods/<title id>/subtitles/<movie name>.srt` in its data folder. If present, it counts the movie's
frames (Y2R conversions after the open; the builder may pick a better signal if found) and draws
the current cue with egui at the bottom of the top screen, white with a dark outline, scaled with
the window. The track ends when the file is closed or another movie opens. Off by default for mods
without subtitle files; a menu toggle to hide them. The fork's CI builds the Windows zip;
`deps/versions.json` points at our fork release until upstream ships the feature.

### Launcher and package

The language screen offers English (our translation, no download) or Japanese. The manifest's
`english` option loses the patch license link and points at our repo. README, package README and
credits change accordingly (No-Check9467 credited for prior work only if they wish; not as a
source). The package grows by the translation data and the image font only.

### Other languages (after English is done)

A guide in `docs/` for contributors: copy `translations/en` to `translations/<code>`, translate,
run the checks, open a pull request; the launcher lists every complete language.

## Order of work

1. Text: message codec, GameData and layout strings, translation of everything, prepare without
   the patch, launcher/manifest changes. Ships a playable English game with Japanese images.
   Plus an optional launcher step "Smooth movies": Zakuro recompiles the game with 3dsrecomp
   (~10 minutes, Zig downloaded by Zakuro if no C compiler). Measured 2026-12-15: opening movie,
   1800 frames, 83 s interpreted vs 7.5 s recompiled. If Zakuro has no command line for it, the
   launcher opens Zakuro's library with instructions, or our fork adds `--recompile`.
2. Images: `.g1t`/texture codecs, redraw recipes for every texture with lettering.
3. Subtitles: Zakuro fork feature, upstream PR, transcription and SRT files.
4. Release v0.4.0, then the language guide.

## Calls made after the builder check (Claude's, open to correction)

- **Which textures.** Every texture in the dump is decoded into the work folder and looked at
  (contact sheets); the ones with Japanese lettering get a recipe. The set of recipe files is the
  list. The old patch's file list is not used.
- **Which strings, and when text is done.** A string is a candidate when it holds Shift-JIS kana or
  kanji; ASCII IDs, paths and debug names are never touched. Done = an automated check that every
  candidate string in the shown files has an English entry, plus a playthrough checklist of the
  main screens (title, new game, map, shop, salon, academy, results, save/load, ending).
- **Fit.** Each string gets a width budget from the original: its widest line in display cells
  (full-width character = the width the game gives it, measured once in Zakuro against ASCII) and
  its line count. The translate tool rejects over-budget English and asks qwen again; a short list
  of accepted exceptions is kept and checked in the playthrough.
- **Growing files.** Offset tables are rebuilt. Where the builder finds a fixed-size field or a size
  stored elsewhere, the English is shortened to fit; no code patching in v0.4.0.
- **Control codes.** Stored as placeholders such as `{1B4B}` and `{05}` in the JSON; prepare and the
  translate tool check that every placeholder of the source is kept, in order.
- **Image quality.** ETC re-encode artifacts are acceptable when not noticeable at native size;
  mipmaps are regenerated from the edited image; a texture shared by several screens is edited once.
- **Subtitle timing.** Cue times from the speech recognizer, checked by watching each movie in
  Zakuro; ±0.5 s is good enough. If the Y2R count does not track frames cleanly, Zakuro times cues
  from the movie's open instead. Audio comes out of the moflex with our own clean-room tool (we
  already parse and repack moflex).
- **Prepare.** Reads the romfs from the dump as today; target under two minutes; Pillow only if it
  adds under about 10 MB to the package, otherwise our own raster code.
- **Zakuro fork.** Pinned in `deps/versions.json` by URL and SHA-256 like today, fetched when the
  package is built, never at prepare time. egui's default fonts are MIT/OFL.
- **Existing players.** The marker moves to `prepared-0.4.0`, so every install prepares again; the
  English prepare empties `mods/0004000000071D00/` first, so no old-patch file survives.
- **Review.** qwen translates with the glossary; a second qwen pass checks consistency; Claude
  reads a sample of every batch and all UI strings; the automated checks above gate the prepare.
- **Names.** Western order, honorifics dropped, katakana loanwords in their English spelling, shop
  and brand names kept as the game's own romanization when it has one.

## Left to the builder

Exact binary formats; which GameData fields are shown text; frame-counting signal in Zakuro; the
font for images (an OFL face close to the original lettering); how long strings are wrapped or
shortened to fit; the test plan per step.
