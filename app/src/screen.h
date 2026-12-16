/* halimj, 2026. GPL-3.0-or-later.
 * gbatime's screen: Mode 4 with two pages, so nothing is ever seen half
 * drawn. Everything draws into scr (an 8-bit picture in EWRAM; colours are
 * palette entries from scr_color). scr_present copies the rows that changed
 * to the hidden page; the pages (and the palette) switch at the next VBlank.
 * Every wait for a refresh presents. */
#ifndef GBT_SCREEN_H
#define GBT_SCREEN_H
#include <stdint.h>

extern uint8_t scr[160 * 240];
/* The palette entry of a 15-bit colour (new ones are taken as needed; when
 * all 256 are taken, those no longer on the screen are freed). */
unsigned scr_color(uint16_t c);
uint16_t night_rgb(uint16_t c);
void scr_set_night(unsigned on, unsigned raw);   /* 6.8: night colours (raw: the lock screen's own) */
/* Rows y0..y1-1 changed. */
void scr_dirty(int y0, int y1);
/* Into the mode (keeps the page shown). */
void scr_mode(void);
/* The changes to the hidden page; it is shown from the next VBlank. */
void scr_present(void);
/* At VBlank (the interrupt): the switch, if one waits. */
void scr_vblank(void);
#endif
