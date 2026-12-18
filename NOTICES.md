# Credits and licences

gbatime is by **halimj** (halimj.itch.io),
**GPL-3.0-or-later** (see `LICENSE`), with the additional permission below.
Files written for this project start with "halimj, 2026.
GPL-3.0-or-later."

Additional permission under GNU GPL version 3 section 7:

If you modify this Program, or any covered work, by linking or combining it
with the Helix MP3 decoder (or a modified version of that library),
containing parts covered by the terms of the RealNetworks Public Source
License 1.0, the licensor of this Program grants you additional permission
to convey the resulting work. Corresponding Source for a non-source form of
such a combination shall include the source code for the parts of the Helix
MP3 decoder used as well as that of the covered work.

halimj grants the same additional permission for his files in
`gbasd/`.

## Code from other projects

- **gbavideo** (halimj, GPL-3.0-or-later, with the same additional
  permission): gbatime is built on its app: start-up, runtime, linker script
  and build, the sound output (9 bits on DirectSound A + B) and interrupt
  handler, keys, fonts and text, the list widget and screens (`ui.c`), the
  folder listing (`browse.c`), the save scheme, the song file reader
  (`songfile.c`), the GAC decoder (`gbv_gac.c`, `gbv_gac_arm.S`,
  `gbv_gac_tables.h`, `gac4.c`) and the MP3 glue (`sound.c` follows its
  `song.c`), the IWRAM overlays and the emulator test runner.
- **gbamp3** (halimj, GPL-3.0-or-later): through gbavideo, the GAC v4
  codec, the MP3 decoder's set-up (mono synthesis, band choice), the
  resampler (`song_rs.c`), `mp3_header.c`, `mp3_copy.c`, `systime.h`, the
  Volume Boost limiter (`boost.h`, `boost_table.h`).
- **gbaSD** (`gbasd/`, git submodule, https://github.com/Xinon232/gbaSD,
  pinned to 3ee9d37) by halimj, **GPL-3.0-or-later**: cart detection,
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

## Arabic letters

`app/src/arabic_data.h` is made by `tools/make_arabic.py` from **Ghoulam
Regular**, (c) 2025 Imad AlFil / mloukhiyye
(https://mloukhiyye.itch.io/ghoulam-arabic-pixel-art-font-version-1),
**CC BY 4.0** (https://creativecommons.org/licenses/by/4.0/); copy in
`app/vendor/ghoulam`. Changed: turned into bitmap glyphs for the GBA.

## The clock's digits

`app/src/digits.h` is drawn by `tools/make_digits.py` from **Inter
SemiBold** by Rasmus Andersson (https://rsms.me/inter), **SIL Open Font
License 1.1**. Only pictures of the digits and the colon are in the ROM;
the font file itself is not distributed.

## The built-in wake-up music

The alarm sounds "Morning" and "Motivation" (the default): "Good Morning" by **Cakeflaps @ You're Perfect Studio** (OpenGameArt.org),
used under **CC0 1.0**, and "Motivation To Wake Up" by **Alex McCulloch /
Pro Sensory** (OpenGameArt.org), **CC0 1.0**; see `assets/README.md`.
The DS build carries smaller copies of the same two pieces
(`app/data/ds/*.mp3`, mono 32 kHz, made by `tools/make_music.py --ds`).

## Nintendo DS and 3DS builds

- **Nintendo DS** (`nds/`): BlocksDS libnds and its ARM7 core (Antonio Nino
  Diaz and others, zlib license, https://github.com/blocksds/sdk). The file
  system is gbaSD's FatFs, as on the GBA.
- **Nintendo 3DS** (`3ds/`): libctru (smea, fincs, WinterMute and others,
  zlib license, https://github.com/devkitPro/libctru), built with devkitPro /
  devkitARM. `app/port/ff_3ds.c` (halimj) replaces FatFs there.
- `app/port/` (halimj): the DS and 3DS sides, after gbawiki's and gbavideo's
  ports (screens, keys, the lid, the sound output); the 3DS sound decoders'
  glue (`ext_*.c`) and the 16-bit resampler (`song_rs.c`) come from gbavideo.
- The icons (`nds/icon.bmp`, `3ds/icon.png`, `3ds/banner.png`) are made by
  `tools/make_icons.py` (halimj).
- **3DS sound formats** (`app/vendor/formats`, gbamp3's copies, as in gbavideo; linked
  only into the 3DS build, for alarm sounds in AAC / M4A, Ogg Vorbis, Opus,
  FLAC and WAV):
  - Helix AAC decoder: **Helix DNA Client technology included. Copyright (c)
    RealNetworks, Inc., 1995-2005. All rights reserved.** RealNetworks Public
    Source License 1.0; by Jon Recker and Ken Cooke; the Arduino version
    (arduino-libhelix, Phil Schatzmann), with gbamp3's small stand-in headers.
  - libopus 1.5.2, libogg 1.3.5 and opusfile 0.12: Xiph.Org Foundation and
    contributors, BSD 3-clause licenses (their `COPYING` files).
  - stb_vorbis (Sean Barrett): public domain or MIT (its `LICENSE`).
  - dr_flac and dr_wav (David Reid, dr_libs): public domain or MIT-0 (its
    `LICENSE`).
