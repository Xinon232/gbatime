/* Halim Jarrar, 2026. GPL-3.0-or-later.
 * Small number formatting without a C library (the Phase 0 test ROM's 3x5
 * screen font is gone: gbatime draws through screen.h). */
#include "text.h"
#include "hw.h"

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
