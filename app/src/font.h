/* halimj, 2026. GPL-3.0-or-later.
 * The app's text on the screen (screen.h), after gbamp3's text.c: UTF-8 text in
 * the SuperFW 16 px font (Latin, Greek, Cyrillic), the 5x7 label font, and
 * gbamp3 / GBAVocab accent folding for sorting names. */
#ifndef GBV_FONT_H
#define GBV_FONT_H
#include <stddef.h>
#include <stdint.h>
#define TXT_HEIGHT 16
#define SMALL_HEIGHT 9     /* with the descenders of g j p q y */
uint32_t utf8_next(const char **s);
#define AR_PUA 0xf000u   /* shaped Arabic: AR_PUA + Ghoulam glyph */
unsigned ar_shape(const char *in, unsigned n, char *out, unsigned max);
unsigned visual_order(uint16_t *cp, unsigned n);
const char *bidi_prep(const char *s);   /* Arabic shaped and in visual order, else s */
unsigned txt_width(const char *s);
/* Draws s from screen x with its first `skip` columns left out, clipped to
 * [x0, x1); txt_draw writes the text's pixels only, txt_draw_bg the whole
 * [x0, x1) x 16 box (text fg, the rest bg). */
void txt_draw(int x, int y, int x0, int x1, const char *s, unsigned skip, uint16_t fg);
void txt_draw_bg(int x, int y, int x0, int x1, const char *s, unsigned skip, uint16_t fg, uint16_t bg);
/* Bytes of s that fit in width px with "..." after them (strlen when all fits, *whole = 1). */
size_t txt_fit(const char *s, unsigned width, unsigned *whole);
/* Text columns [from, from + width) of s as 16-bit column masks (bit 0 the
 * top row) into cols; returns the columns that have text. */
unsigned txt_columns(const char *s, unsigned from, unsigned width, uint16_t *cols);
unsigned small_width(const char *s);
void small_draw(int x, int y, const char *s, uint16_t color);
/* Subtitle fonts: the 5x7 label font (9 rows with descenders), the SuperFW
 * font compact (its 16 rows merged to 12: rows 0+1, 4+5, 10+11, 13+14) and
 * full size (16 rows). */
enum { FONT_SMALL, FONT_MEDIUM, FONT_BIG };
extern const uint8_t font_rows[3];
/* The columns of code point c in font f (bit 0 the top row) into cols (at
 * least 96 entries), spacing included; returns the advance in pixels, 0 when
 * the small font has no such letter (non-Latin). */
unsigned font_glyph(unsigned f, uint32_t c, uint16_t *cols);
unsigned font_advance(unsigned f, uint32_t c);   /* (the same advance, without the columns) */
/* A line in font f: its width, and drawn (text pixels only, clipped at the right edge). */
unsigned line_width(unsigned f, const char *s);
void font_draw(unsigned f, int x, int y, const char *s, uint16_t fg);
/* Case- and accent-insensitive comparison (GBAVocab's folding). */
int fold_compare(const char *a, const char *b);
#endif
