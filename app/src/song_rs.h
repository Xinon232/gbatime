/* halimj, 2026. GPL-3.0-or-later with the additional permission described in NOTICES.md (linking with the Helix MP3 decoder).
 * 5.0: gbamp3's resample (main.c, v1.1) for songs: linear interpolation
 * from the MP3 decoder's rate (step / scale of 32768 Hz, scale = 32768 <<
 * (shift - 1)) to 32768 Hz, the Volume Boost (gain, 256: none) once per
 * decoded sample, out as 9 bits on two int8 halves (DirectSound A + B). */
#ifndef GBV_SONG_RS_H
#define GBV_SONG_RS_H
#include <stdint.h>
#include "smp.h"
struct song_rs {
  uint32_t phase, step, scale, shift;
  int32_t prev, have, gain, err;
};
/* Up to max samples into a / b; returns how many. */
unsigned song_resample(struct song_rs *r, const int16_t *in, unsigned n, gbv_smp *a, gbv_smp *b, unsigned max);
#endif
