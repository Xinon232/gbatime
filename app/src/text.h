/* Halim Jarrar, 2026. GPL-3.0-or-later. Number formatting. */
#ifndef GBV_TEXT_H
#define GBV_TEXT_H
#include <stdint.h>
#define RGB15(r, g, b) ((uint16_t)((r) | (g) << 5 | (b) << 10))
char *fmt_time(char *o, uint32_t seconds);
char *fmt_u(char *o, uint32_t v);
char *fmt_s(char *o, const char *s);
char *fmt_dec2(char *o, uint64_t value, uint64_t div);
char *fmt_ms(char *o, uint64_t cycles);
#endif
