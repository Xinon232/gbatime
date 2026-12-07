/* Halim Jarrar, 2026. GPL-3.0-or-later.
 * A 3x5 pixel font drawn at twice its size in mode 3 (8 x 12 cells, 30
 * columns x 13 rows), and small number formatting without a C library
 * (from the Phase 0 test ROM; Phase 2 brings the app fonts). */
#include "text.h"
#include "hw.h"

/* Rows top to bottom, 3 bits each, the high bit is the left pixel. */
#define G(a, b, c, d, e) ((a) << 12 | (b) << 9 | (c) << 6 | (d) << 3 | (e))
static const uint16_t font[96] = {
  [' ' - 32] = 0,
  ['!' - 32] = G(2, 2, 2, 0, 2), ['#' - 32] = G(5, 7, 5, 7, 5), ['%' - 32] = G(5, 1, 2, 4, 5),
  ['\'' - 32] = G(2, 2, 0, 0, 0), ['(' - 32] = G(1, 2, 2, 2, 1), [')' - 32] = G(4, 2, 2, 2, 4),
  ['*' - 32] = G(5, 2, 5, 0, 0), ['+' - 32] = G(0, 2, 7, 2, 0), [',' - 32] = G(0, 0, 0, 2, 4),
  ['-' - 32] = G(0, 0, 7, 0, 0), ['.' - 32] = G(0, 0, 0, 0, 2), ['/' - 32] = G(1, 1, 2, 4, 4),
  ['0' - 32] = G(7, 5, 5, 5, 7), ['1' - 32] = G(2, 6, 2, 2, 7), ['2' - 32] = G(7, 1, 7, 4, 7),
  ['3' - 32] = G(7, 1, 7, 1, 7), ['4' - 32] = G(5, 5, 7, 1, 1), ['5' - 32] = G(7, 4, 7, 1, 7),
  ['6' - 32] = G(7, 4, 7, 5, 7), ['7' - 32] = G(7, 1, 1, 1, 1), ['8' - 32] = G(7, 5, 7, 5, 7),
  ['9' - 32] = G(7, 5, 7, 1, 7), [':' - 32] = G(0, 2, 0, 2, 0), ['<' - 32] = G(1, 2, 4, 2, 1),
  ['=' - 32] = G(0, 7, 0, 7, 0), ['>' - 32] = G(4, 2, 1, 2, 4), ['?' - 32] = G(7, 1, 2, 0, 2),
  ['A' - 32] = G(2, 5, 7, 5, 5), ['B' - 32] = G(6, 5, 6, 5, 6), ['C' - 32] = G(3, 4, 4, 4, 3),
  ['D' - 32] = G(6, 5, 5, 5, 6), ['E' - 32] = G(7, 4, 6, 4, 7), ['F' - 32] = G(7, 4, 6, 4, 4),
  ['G' - 32] = G(3, 4, 5, 5, 3), ['H' - 32] = G(5, 5, 7, 5, 5), ['I' - 32] = G(7, 2, 2, 2, 7),
  ['J' - 32] = G(1, 1, 1, 5, 2), ['K' - 32] = G(5, 5, 6, 5, 5), ['L' - 32] = G(4, 4, 4, 4, 7),
  ['M' - 32] = G(5, 7, 7, 5, 5), ['N' - 32] = G(6, 5, 5, 5, 5), ['O' - 32] = G(2, 5, 5, 5, 2),
  ['P' - 32] = G(6, 5, 6, 4, 4), ['Q' - 32] = G(2, 5, 5, 6, 3), ['R' - 32] = G(6, 5, 6, 5, 5),
  ['S' - 32] = G(3, 4, 2, 1, 6), ['T' - 32] = G(7, 2, 2, 2, 2), ['U' - 32] = G(5, 5, 5, 5, 7),
  ['V' - 32] = G(5, 5, 5, 5, 2), ['W' - 32] = G(5, 5, 7, 7, 5), ['X' - 32] = G(5, 5, 2, 5, 5),
  ['Y' - 32] = G(5, 5, 2, 2, 2), ['Z' - 32] = G(7, 1, 2, 4, 7), ['[' - 32] = G(3, 2, 2, 2, 3),
  [']' - 32] = G(6, 2, 2, 2, 6), ['_' - 32] = G(0, 0, 0, 0, 7),
};

void text_clear(uint16_t color) {
  uint32_t c = color | (uint32_t)color << 16;
  uint32_t *v = (uint32_t *)VRAM;
  for (unsigned i = 0; i < 240 * 160 / 2; i++) v[i] = c;
}

unsigned text_glyph(unsigned ch) {
  if (ch >= 'a' && ch <= 'z') ch -= 32;
  if (ch < 32 || ch > 127) ch = '?';
  return font[ch - 32];
}

void text_draw(unsigned col, unsigned row, const char *s, uint16_t color) {
  for (; *s && col < 30; s++, col++) {
    unsigned ch = (unsigned char)*s;
    if (ch == '\n') break;
    unsigned g = text_glyph(ch);
    for (unsigned y = 0; y < 5; y++)
      for (unsigned x = 0; x < 3; x++)
        if (g >> ((4 - y) * 3 + (2 - x)) & 1) {
          uint16_t *p = VRAM + (row * 12 + 1 + y * 2) * 240 + col * 8 + 1 + x * 2;
          p[0] = p[1] = p[240] = p[241] = color;
        }
  }
}

/* Draws text with '\n' separated lines from (0, row). */
void text_block(unsigned row, const char *s, uint16_t color) {
  while (*s && row < 13) {
    text_draw(0, row++, s, color);
    while (*s && *s != '\n') s++;
    if (*s) s++;
  }
}

void text_fill(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t color) {
  for (unsigned j = y; j < y + h && j < 160; j++)
    for (unsigned i = x; i < x + w && i < 240; i++) VRAM[j * 240 + i] = color;
}

/* "m:ss" or "h:mm:ss" */
char *fmt_time(char *o, uint32_t s) {
  uint32_t h = s / 3600, m = s / 60 % 60;
  s %= 60;
  if (h) {
    o = fmt_u(o, h);
    *o++ = ':';
    *o++ = (char)('0' + m / 10);
    *o++ = (char)('0' + m % 10);
  } else {
    o = fmt_u(o, m);
  }
  *o++ = ':';
  *o++ = (char)('0' + s / 10);
  *o++ = (char)('0' + s % 10);
  *o = 0;
  return o;
}

char *fmt_u(char *o, uint32_t v) {
  char t[12];
  int n = 0;
  do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
  while (n) *o++ = t[--n];
  *o = 0;
  return o;
}

char *fmt_s(char *o, const char *s) {
  while (*s) *o++ = *s++;
  *o = 0;
  return o;
}

/* value / div with two decimals */
char *fmt_dec2(char *o, uint64_t value, uint64_t div) {
  uint64_t c = div ? (value * 100u + div / 2) / div : 0;
  o = fmt_u(o, (uint32_t)(c / 100));
  *o++ = '.';
  unsigned f = (unsigned)(c % 100);
  *o++ = (char)('0' + f / 10);
  *o++ = (char)('0' + f % 10);
  *o = 0;
  return o;
}

/* CPU cycles as milliseconds */
char *fmt_ms(char *o, uint64_t cycles) { return fmt_dec2(o, cycles * 1000u, CPU_HZ); }
