# The Helix MP3 decoder in gbavideo

**Helix DNA Client technology included. Copyright (c) RealNetworks, Inc.,
1995-2002. All rights reserved.**

`src/libhelix-mp3` and `src/utils` are gbamp3's modified copy of the Helix
fixed-point MP3 decoder (Jon Recker / Ken Cooke, RealNetworks; through
Phil Schatzmann's arduino-libhelix), taken from gbamp3 (Halim Jarrar,
https://github.com/Xinon232/gbamp3, `player/vendor/arduino-libhelix`) for
gbavideo 5.0. It stays under the **RealNetworks Public Source License 1.0**
(`RPSL.txt`, `LICENSE.txt` here; the alternative `RCSL.txt` is kept as in
the upstream distribution). gbamp3's changes are listed in gbamp3's
`MODIFICATIONS.md` and marked with their dates in the files.

gbavideo's change, marked "2026-12-03 (gbavideo 5.0)" in the files:

- `hufftabs.c`: `huffTable` is no longer placed in EWRAM (`.ewram`) but
  stays in ROM.
- `huffman.c`, `coder.h`: the table is read through the new pointer
  `huffTablePtr` (by default `huffTable`); the player points it at a copy
  in RAM while a song plays.

Build-level only (no source line changed): gbavideo's `app/build.py` places
the decoder's hot code in an IWRAM overlay shared with the video decoder
(`app/src/iwov.c`) and builds the Huffman decoder as Thumb code in ROM.
