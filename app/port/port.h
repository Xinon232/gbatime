/* halimj, 2026. GPL-3.0-or-later.
 * gbatime on the Nintendo DS and 3DS: what the app (built with GBT_PORT)
 * needs from the console (port_nds.c, port_3ds.c); after gbawiki's port.
 * The app draws into its 8-bit picture (screen.h) as on the GBA; here its
 * two pages and palette are the console's, shown from the next refresh.
 * Sound is gbamp3's port scheme (as gbavideo's): 16-bit left and right
 * rings go on to a looping hardware buffer (DS) or the DSP (3DS), 16
 * samples per call of the sound function (port_time.c). */
#pragma once
#include <stdint.h>
void port_init(void);              /* screens, keys, sound, the refresh (calls port_refresh about 60 times a second) */
void port_ready(void);             /* the card is mounted: the screen chosen before */
void port_refresh(void);           /* port_time.c: one refresh (vblank_count, keys, the page switch) */
unsigned port_ticks(void);         /* 16.76 MHz, as the GBA's 16.78 */
uint64_t port_ms(void);            /* ms since start, by the console's own counter (clock.c) */
unsigned port_keys(void);          /* GBA key bits, pressed = 1 (none while the lid is closed) */
void port_halt(void);              /* until the next refresh (or sound buffer) */
unsigned port_irq_off(void);
void port_irq_restore(unsigned state);
int port_width_changed(void);      /* once after X switched to a screen of another width (the 3DS) */
/* The pages: rows y0..y1 of the picture (scr_w wide) into page h; the page
 * shown; the switch (at the refresh); the palette (256 BGR555 colours). */
void port_copy(unsigned h, unsigned y0, unsigned y1, const uint8_t *src);
unsigned port_page_shown(void);
void port_flip(void);
void port_palette(const uint16_t *pal);
/* Sound: period in GBA cycles a sample (512: 32768 Hz, 380: 44151 Hz), or
 * AUDIO_HZ(rate) (audio.h). */
#define PORT_LEAD 256u   /* samples put before the sound starts */
void port_audio_begin(unsigned period);
void port_audio_put(const int16_t *l, const int16_t *r, unsigned at);   /* 16 samples from the rings at `at` */
void port_audio_run(unsigned period, void (*fn)(void));
void port_audio_halt(void);
unsigned port_audio_delay(void);   /* samples handed on but not heard yet */
#ifdef __3DS__
#define PORT_SD_LINE "#SD card: the 3DS's (libctru)"
#else
#define PORT_SD_LINE "#SD card: FatFs, DLDI (libnds)"
#endif
