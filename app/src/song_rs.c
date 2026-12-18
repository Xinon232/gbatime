/* halimj, 2026. GPL-3.0-or-later with the additional permission described in NOTICES.md (linking with the Helix MP3 decoder).
 * 5.0: a song's MP3 sound to 32768 Hz (song_rs.h). ARM code in the MP3
 * decoder's IWRAM overlay (iwov.h), as gbamp3's resample: from ROM it took
 * over a third of a 320 kbps frame's time. */
#include "song_rs.h"
/* The Volume Boost's limiter curve: gbv_audio.c's table is in the video
 * overlay, which the MP3 decoder replaces; this copy is in ROM (read only
 * above the knee). */
#define boost_curve song_rs_curve
#include "boost.h"
#include "boost_table.h"
const int16_t song_rs_curve[257] = BOOST_CURVE;

#ifndef GBT_PORT
__attribute__((section(".iwram"), target("arm"), noinline))
#endif
unsigned song_resample(struct song_rs *r, const int16_t *in, unsigned n, gbv_smp *__restrict a, gbv_smp *__restrict b, unsigned max) {
  unsigned w = 0, ph = r->phase, st = r->step, sc = r->scale, sh = r->shift;
  int pl = r->prev, have = r->have, g = r->gain, e = r->err;
  for (unsigned i = 0; i < n; i++) {
    int l = in[i];
    if (g != 256) l = boost_apply(l, g);
    if (!have) { pl = l; have = 1; ph = 0; }
    int dl = l - pl;
    while (ph <= sc && w < max) {
#ifdef __3DS__
      int y = pl + ((dl * (int)(((uint64_t)ph << 14) / sc) + 8192) >> 14) + e;   /* (any scale: the 3DS's 44151 Hz too) */
#else
      int y = pl + ((dl * (int)(ph >> sh) + 8192) >> 14) + e;   /* (ph >> sh: 0 .. 16384) */
#endif
#ifdef GBT_PORT
      if (y > 32767) y = 32767;
      else if (y < -32768) y = -32768;
      e = 0;
      a[w] = (gbv_smp)(y >> 1);
      b[w] = (gbv_smp)(y - (y >> 1));
#else
      if (y > 32511) y = 32511;
      else if (y < -32768) y = -32768;
      int q = (y + 64) >> 7;                                    /* 9 bits, noise shaped (gbv_gac.c's SH9) */
      e = y - (q << 7);
      int ha = q >> 1;
      a[w] = (int8_t)ha;
      b[w] = (int8_t)(q - ha);
#endif
      w++;
      ph += st;
    }
    if (ph > sc) ph -= sc;
    pl = l;
  }
  r->phase = ph;
  r->prev = pl;
  r->have = have;
  r->err = e;
  return w;
}
