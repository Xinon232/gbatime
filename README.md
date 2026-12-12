# gbatime

An alarm clock for the Game Boy Advance, by Halim Jarrar. Big digits, up to
ten daily alarms with snooze, a stopwatch and a countdown. Alarms play
`.mp3` or gbamp3's `.gac` files from the SD card (SuperCard SD, EZ-Flash
Omega, EverDrive GBA through gbaSD; FAT32 and exFAT), or two built-in pieces
of music (Motivation, the default, and Morning). L+R locks the keys while the screen keeps showing the time.

- The ROM: `roms/gbatime.gba` (checksums in `roms/SHA256SUMS`).
- The manual: `gbatime-manual.pdf` (source: `docs/manual.md`).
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
    python3 tools/build_manual_pdf.py    # gbatime-manual.pdf

`test_app.py` checks the clock against the emulated CPU clock (600 s), the
clock correction, alarms with the built-in sound, an MP3, a GAC file (with
gbamp3's tools beside this repository) and a missing file, a 320 kbps MP3
on every cart without a gap, snooze, a missed alarm, the countdown (in the
background and while locked), the stopwatch, the lock, importing (also 12
MB while the clock keeps time), editing / deleting alarms, settings and
the save on the card.
