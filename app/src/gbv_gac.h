/* halimj, 2026. GPL-3.0-or-later.
 * GAC sound (audio format 3, gbavideo 2.0): gbamp3's GAC v4 codec, one
 * block per packet (converter/gacv.py has the layout and the reference
 * decoder). Shared by the player and host/gbvdec.c. */
#ifndef GBV_GAC_H
#define GBV_GAC_H
#include <stdint.h>
#include "smp.h"

/* Decodes a packet's GAC sound (bytes long) into its n samples as the
 * player's 9-bit output: a[i] + b[i] (noise shaped with *err, the Volume
 * Boost gain g in Q8, 256 = 0 dB). Every packet decodes on its own. */
void gbv_gac_decode(const uint8_t *src, unsigned bytes, unsigned n, gbv_smp *a, gbv_smp *b, int g, int32_t *err);

/* The same, but the decoded 16-bit samples (tests). */
void gbv_gac_decode16(const uint8_t *src, unsigned bytes, unsigned n, int16_t *out);

/* 5.0: a block of a GAC song file (gbamp3's .gac), decoded a unit (64
 * frames) at a time; mono: the mid channel. */
struct gbv_gacblk {
  uint32_t acc;
  unsigned cnt;
  const uint16_t *p, *end;
  unsigned idx_m, idx_s, order, side, left, skip;
  int32_t c[8], x[8 + 64];
};
/* b: the block (it must stay there while decoding); frames: its frames (at
 * most the file's remaining); skip: frames to decode without output. */
void gbv_gacblk_begin(struct gbv_gacblk *g, const uint8_t *b, unsigned channels, unsigned frames, unsigned skip);
unsigned gbv_gacblk_units(struct gbv_gacblk *g, unsigned units, gbv_smp *a, gbv_smp *b, int gain, int32_t *err);
#endif
