# Credits and licences

gbatime is by **Halim Jarrar** (gba@halim-jarrar.de, halimj.itch.io),
**GPL-3.0-or-later** (see `LICENSE`), with the additional permission below.
Files written for this project start with "Halim Jarrar, 2026.
GPL-3.0-or-later."

Additional permission under GNU GPL version 3 section 7:

If you modify this Program, or any covered work, by linking or combining it
with the Helix MP3 decoder (or a modified version of that library),
containing parts covered by the terms of the RealNetworks Public Source
License 1.0, the licensor of this Program grants you additional permission
to convey the resulting work. Corresponding Source for a non-source form of
such a combination shall include the source code for the parts of the Helix
MP3 decoder used as well as that of the covered work.

Halim Jarrar grants the same additional permission for his files in
`gbasd/`.

## Code from other projects

- **gbavideo** (Halim Jarrar, GPL-3.0-or-later, with the same additional
  permission): gbatime is built on its app: start-up, runtime, linker script
  and build, the sound output (9 bits on DirectSound A + B) and interrupt
  handler, keys, fonts and text, the list widget and screens (`ui.c`), the
  folder listing (`browse.c`), the save scheme, the song file reader
  (`songfile.c`), the GAC decoder (`gbv_gac.c`, `gbv_gac_arm.S`,
  `gbv_gac_tables.h`, `gac4.c`) and the MP3 glue (`sound.c` follows its
  `song.c`), the IWRAM overlays and the emulator test runner.
- **gbamp3** (Halim Jarrar, GPL-3.0-or-later): through gbavideo, the GAC v4
  codec, the MP3 decoder's set-up (mono synthesis, band choice), the
  resampler (`song_rs.c`), `mp3_header.c`, `mp3_copy.c`, `systime.h`, the
  Volume Boost limiter (`boost.h`, `boost_table.h`).
- **gbaSD** (`gbasd/`, git submodule, https://github.com/Xinon232/gbaSD,
  pinned to 3ee9d37) by Halim Jarrar, **GPL-3.0-or-later**: cart detection,
  the EZ-Flash Omega and EverDrive GBA drivers, the emulator cart models and
  the large-card kit used by the tests. It contains the **SuperFW**
  SuperCard SD driver by David Guillen Fandos (GPL-3.0-or-later), krikzz's
  EverDrive GBA SD code (edio-gba, **MIT**) and **FatFs R0.15** by ChaN
  (permissive licence in each file).
- **Helix MP3 decoder — RealNetworks Public Source License 1.0.**
  **Helix DNA Client technology included. Copyright (c) RealNetworks, Inc.,
  1995-2002. All rights reserved.** Jon Recker / Ken Cooke (Helix MP3
  decoder), RealNetworks, Phil Schatzmann (arduino-libhelix). gbamp3's
  modified copy is in `app/vendor/libhelix` with its licence texts
  (`RPSL.txt`, `LICENSE.txt`, `RCSL.txt`) and its list of changes
  (`MODIFICATIONS.md`).
- **SuperFW font renderer, UTF-8 helpers and font data** by David Guillen
  Fandos, **GPL-3.0-or-later** (`app/vendor/superfw_font`, see its
  `NOTICE.txt`).

## The clock's digits

`app/src/digits.h` is drawn by `tools/make_digits.py` from **Inter
SemiBold** by Rasmus Andersson (https://rsms.me/inter), **SIL Open Font
License 1.1**. Only pictures of the digits and the colon are in the ROM;
the font file itself is not distributed.

## The built-in alarm

"Alarm Sound Effect" by **bonzille** (OpenGameArt.org), **CC0 1.0**; see
`assets/README.md`.

## The built-in wake-up music

"Good Morning" by **Cakeflaps @ You're Perfect Studio** (OpenGameArt.org),
used under **CC0 1.0**, and "Motivation To Wake Up" by **Alex McCulloch /
Pro Sensory** (OpenGameArt.org), **CC0 1.0**; see `assets/README.md`.
