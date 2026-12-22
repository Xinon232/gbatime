# gbatime

An alarm clock for the Game Boy Advance, by halimj. Big digits, up to
ten daily alarms with snooze, a stopwatch and a countdown. Alarms play
`.mp3` or gbamp3's `.gb3` files from the SD card (SuperCard SD, EZ-Flash
Omega, EverDrive GBA through gbaSD; FAT32 and exFAT), or two built-in pieces
of music (Motivation, the default, and Morning). L+R locks the keys while the screen keeps showing the time.

- The ROM: `roms/gbatime.gba` (checksums in `roms/SHA256SUMS`).
- The manual: `apps-manual.pdf` (all eight apps; source: `docs/manual/` in the gbamp3 repository; the details of gbatime alone: `docs/manual.md`).
- Credits and licences: `NOTICES.md`. GPL-3.0-or-later (`LICENSE`).

The GBA has no real-time clock: the time is counted from the CPU's crystal
(timers 2 + 3 and timer 3's overflow interrupt, `app/src/clock.c`) and set
at every start; keep the GBA switched on. A flashcart's own clock (the
cartridge GPIO port, `app/src/rtc.c`) is looked for at the first start and,
when found, gives the time at every start.

## Building

devkitARM (plain gcc / ld / objcopy / gbafix, no libgba) and Python 3:

    git submodule update --init
    python3 app/build.py            # app/build/gbatime.gba
    python3 app/build.py --release  # also roms/gbatime.gba and roms/SHA256SUMS

`tools/make_digits.py` (the clock's digits from Inter) and
`tools/make_music.py` (the built-in music) write files that are committed;
run them only to change those.

## Tests

In mGBA (libmgba) on gbaSD's cart models, with sparse card images
(exfatprogs, dosfstools):

    python3 tests/test_app.py            # all three cart models
    python3 tests/screens.py             # docs/screens/*.png

`test_app.py` checks the clock against the emulated CPU clock (600 s), the
clock correction, alarms with the built-in sound, an MP3, a GB3 file (with
gbamp3's tools beside this repository) and a missing file, a 320 kbps MP3
on every cart without a gap, snooze, a missed alarm, the countdown (in the
background and while locked), the stopwatch, the lock, importing (also 12
MB while the clock keeps time), editing / deleting alarms, settings and
the save on the card.

## Nintendo DS (preview)

`nds/` builds **gbatime.nds** with BlocksDS (`make -C nds`, or the
`skylyrac/blocksds` docker image). The same app, views, keys and `/gbatime`
files as on the GBA (the alarms and settings stay readable by the GBA app),
read from the DS flashcart's own microSD (its DLDI driver, patched in by the
flashcart menu) or the DSi SD slot, under gbaSD's FatFs. `app/port/` stands
in for the GBA's hardware.

- 256 x 192: the clock, the lists and the lock screens are centred, the
  lists show more rows.
- It starts on the **bottom screen**; **hold X for 1 s** for the top screen
  (kept in `/gbatime/SCREEN.NDS`). No touch controls.
- **Real-Time Clock**: the DS's own clock, on at the first start (it can be
  turned off in Settings > General; then the time is set as on the GBA).
- Alarm sounds: `.mp3` and `.gb3` (16-bit sound), and the two built-in pieces.
- Closing the lid turns the screens off and locks the keys until it opens;
  the clock, the countdown and the alarms keep running and ring with the
  lid closed.
- Tested in melonDS (`tests/nds/test_nds.py`), not on real hardware yet.

## Nintendo 3DS (preview)

`3ds/` builds **gbatime.3dsx** with devkitPro (devkitARM + libctru;
`make -C 3ds`, or the `devkitpro/devkitarm` docker image), the files on the
3DS's own SD card (`sdmc:/gbatime/`, the same files as on the GBA).

- Copy `gbatime.3dsx` to `/3ds/` and start it from the Homebrew Launcher,
  or install `gbatime.cia` (for example with FBI) for a HOME Menu icon
  (`make -C 3ds cia`: needs bannertool and makerom).
- It starts on the **bottom screen** (320 x 240); **hold X for 1 s** for the
  **top screen** (400 x 240). Kept in `/gbatime/SCREEN.3DS`.
- **Large**, always: the GBA's layout drawn 1.5 times bigger on the top
  screen (1.33 on the bottom one), over the whole screen (no smaller size:
  it is hard to read on the 3DS).
- **Real-Time Clock**: the system clock. The D-pad or the Circle Pad; no
  touch controls.
- Alarm and countdown sounds: `.mp3`, `.gb3`, and also **AAC / M4A, Ogg
  Vorbis, Opus, FLAC and WAV** (gbamp3's decoders).
- Closing the lid turns the screens off and locks the keys until it opens;
  alarms still ring. Sound works without a DSP firmware dump: the card's own
  `/3ds/dspfirm.cdc` is used when it is there, else the free OpenDSP firmware
  inside the app.
- Tested in Azahar (`tests/3ds/test_3ds.py`), not on real hardware yet.
