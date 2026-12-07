/* Halim Jarrar, 2026. GPL-3.0-or-later. Text on the mode 3 screen. */
#ifndef GBV_TEXT_H
#define GBV_TEXT_H
#include <stdint.h>
#define RGB15(r, g, b) ((uint16_t)((r) | (g) << 5 | (b) << 10))
void text_clear(uint16_t color);
void text_draw(unsigned col, unsigned row, const char *s, uint16_t color);
void text_block(unsigned row, const char *s, uint16_t color);
void text_fill(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t color);
unsigned text_glyph(unsigned ch);   /* 3x5 bits, rows top to bottom, high bit left */
char *fmt_time(char *o, uint32_t seconds);
char *fmt_u(char *o, uint32_t v);
char *fmt_s(char *o, const char *s);
char *fmt_dec2(char *o, uint64_t value, uint64_t div);
char *fmt_ms(char *o, uint64_t cycles);
#endif
