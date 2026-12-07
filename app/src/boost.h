/* Halim Jarrar, 2026. GPL-3.0-or-later.
 * Volume Boost, taken from gbamp3 (player/src/boost.h, v0.9.5): a digital
 * gain (+3 / +6 / +9 dB) and a stateless soft limiter above the knee
 * (-3 dBFS), applied to 16-bit samples before they become 8-bit. Same curve
 * and arithmetic as gbamp3 (boost_table.h). */
#ifndef GBV_BOOST_H
#define GBV_BOOST_H
#include <stdint.h>
#include "boost_table.h"
#define BOOST_LEVELS 4
static const uint16_t boost_gains[BOOST_LEVELS] = BOOST_GAINS;
extern const int16_t boost_curve[257];

static inline __attribute__((always_inline)) int boost_limit(int v) {
  int a = v < 0 ? -v : v;
  unsigned u = (unsigned)(a - BOOST_KNEE), i = u >> 10;
  int y = i >= 256 ? boost_curve[256] : boost_curve[i] + (((boost_curve[i + 1] - boost_curve[i]) * (int)(u & 1023)) >> 10);
  y += BOOST_KNEE;
  return v < 0 ? -y : y;
}
/* x: a 16-bit sample; g: Q8 gain, 256 = 0 dB (callers skip the call then). */
static inline __attribute__((always_inline)) int boost_apply(int x, int g) {
  int v = (x * g) >> 8;
  return (unsigned)(v + BOOST_KNEE) > 2u * BOOST_KNEE ? boost_limit(v) : v;
}
#endif
