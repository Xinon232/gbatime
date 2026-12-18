/* halimj, 2026. GPL-3.0-or-later.
 * The 3DS "Large" picture: the app draws a smaller page (266 x 160 for the
 * top screen, 240 x 180 for the bottom one: the GBA's layout 1.5 / 1.33
 * times bigger) and it is drawn over the whole screen here. Each screen
 * pixel takes the colours of the page pixels it covers, by area: strokes
 * keep one width, with at most one blended pixel at an edge.
 * The framebuffer is turned (column x is 240 pixels, bottom to top). */
#ifndef SCALE3DS_H
#define SCALE3DS_H
#include <stdint.h>

#define SC_H 240u
#define SC_SPREAD(c) (((uint32_t)(c) | (uint32_t)(c) << 16) & 0x07E0F81Fu)

/* the screen size of the Large page: 1.5 on the top screen, 1.33 below */
static inline unsigned large_w(unsigned top) { return top ? 266u : 240u; }
static inline unsigned large_h(unsigned top) { return top ? 160u : 180u; }

static uint16_t sc_x0[400], sc_y0[SC_H];
static uint8_t sc_wx[400], sc_wy[SC_H];
static uint32_t sc_row[SC_H][400];
static unsigned sc_pw, sc_ph, sc_sw;

/* screen pixel i of n covers page pixels i*p/n .. (i+1)*p/n (p < n) */
static void sc_axis(unsigned n, unsigned p, uint16_t *at, uint8_t *w) {
  for (unsigned i = 0; i < n; i++) {
    unsigned a = i * p / n, b = a + 1;
    at[i] = (uint16_t)a;
    w[i] = 0;
    if ((i + 1) * p > b * n && b < p) w[i] = (uint8_t)(((i + 1) * p - b * n) * 32u / p);   /* the share of page pixel a+1 */
  }
}

/* page: pw x ph 8-bit pixels; pal: RGB565 colours; fb: the sw x 240 screen */
static void scale_draw(uint16_t *fb, unsigned sw, const uint8_t *page, unsigned pw, unsigned ph, const uint16_t *pal) {
  if (pw != sc_pw || ph != sc_ph || sw != sc_sw) {
    sc_axis(sw, pw, sc_x0, sc_wx);
    sc_axis(SC_H, ph, sc_y0, sc_wy);
    sc_pw = pw; sc_ph = ph; sc_sw = sw;
  }
  for (unsigned y = 0; y < ph; y++) {   /* across: each page row to the screen's width */
    const uint8_t *p = page + y * pw;
    uint32_t *r = sc_row[y];
    for (unsigned x = 0; x < sw; x++) {
      unsigned a = sc_x0[x], w = sc_wx[x];
      uint32_t c = SC_SPREAD(pal[p[a]]);
      if (w) c = ((c * (32u - w) + SC_SPREAD(pal[p[a + 1]]) * w) >> 5) & 0x07E0F81Fu;
      r[x] = c;
    }
  }
  for (unsigned x = 0; x < sw; x++) {   /* down: two rows at most */
    uint16_t *col = fb + x * SC_H;
    for (unsigned y = 0; y < SC_H; y++) {
      unsigned a = sc_y0[y], w = sc_wy[y];
      uint32_t c = sc_row[a][x];
      if (w) c = ((c * (32u - w) + sc_row[a + 1][x] * w) >> 5) & 0x07E0F81Fu;
      else c &= 0x07E0F81Fu;
      col[SC_H - 1 - y] = (uint16_t)((c & 0xF81Fu) | (c >> 16 & 0x07E0u));
    }
  }
}
#endif
