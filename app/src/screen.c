/* halimj, 2026. GPL-3.0-or-later. The two pages (screen.h). */
#include "screen.h"
#include "hw.h"
#include "stats.h"

#ifdef GBT_PORT
/* The DS and 3DS (app/port): the two pages are the console's (port_copy);
 * the page shown and its palette switch at the next refresh as on the GBA. */
int scr_w, scr_h;
unsigned ui_resized;
#else

#define PAGE(i) ((volatile uint32_t *)(0x06000000u + (i) * 0xA000u))
#define BG_PAL ((volatile uint16_t *)0x05000000u)
#define CHUNK_ROWS 4u            /* rows a DMA: 240 words, ~1700 cycles, so the sound's interrupt is not held up */
#endif

uint8_t scr[SCR_H_MAX * SCR_W_MAX] __attribute__((aligned(4)));
static uint16_t pal[256];
static uint8_t taken[256];
static volatile unsigned pal_new, flip_pending;
static int lo[2] = {0, 0}, hi[2] = {SCR_H_MAX, SCR_H_MAX};          /* each page's rows still to copy */
static uint16_t cache_c[4];
static uint8_t cache_i[4], cache_ok[4], cache_next;

static void free_unused(void) {
  while (flip_pending) halt();                            /* (the page about to show is scr as it was) */
  uint8_t used[256] = {0};
  const uint32_t *p = (const uint32_t *)scr;
  for (unsigned i = 0; i < (unsigned)(SCR_H * SCR_W) / 4; i++) {
    uint32_t v = p[i];
    used[v & 255] = used[v >> 8 & 255] = used[v >> 16 & 255] = used[v >> 24] = 1;
  }
  for (unsigned i = 0; i < 256; i++) taken[i] = used[i];
  for (unsigned i = 0; i < 4; i++) cache_ok[i] = 0;
  STATS->pal_frees++;
}

/* 6.8 night mode: light and dark swap, the hue stays (white paper turns
 * black, black text light grey, the light-blue bar dark blue, grey stays
 * readable), a little dimmed. The lock screen keeps its own colours (raw). */
static unsigned scr_night, scr_raw;
uint16_t night_rgb(uint16_t c) {
  int r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;
  int mx = r > g ? (r > b ? r : b) : (g > b ? g : b), mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
  int s = 31 - mx - mn;
  r = (r + s) * 7 / 8; g = (g + s) * 7 / 8; b = (b + s) * 7 / 8;
  return (uint16_t)(r | g << 5 | b << 10);
}
void scr_set_night(unsigned on, unsigned raw) {
  if (on == scr_night && raw == scr_raw) return;
  scr_night = on; scr_raw = raw;
  for (unsigned i = 0; i < 4; i++) cache_ok[i] = 0;
}
unsigned scr_color(uint16_t c) {
  c &= 0x7fff;
  for (unsigned i = 0; i < 4; i++)
    if (cache_ok[i] && cache_c[i] == c) return cache_i[i];
  uint16_t in = c;
  if (scr_night && !scr_raw) c = night_rgb(c);
  int fr = -1;
  unsigned idx = 0;
  for (unsigned pass = 0; pass < 2; pass++) {
    for (unsigned i = 0; i < 256; i++) {
      if (taken[i] && pal[i] == c) { idx = i; goto found; }
      if (!taken[i] && fr < 0) fr = (int)i;
    }
    if (fr >= 0) break;
    free_unused();
  }
  if (fr < 0) {                                           /* (cannot happen: a screen has fewer colours) */
    unsigned best = ~0u;
    for (unsigned i = 0; i < 256; i++) {
      int dr = (int)(pal[i] & 31) - (int)(c & 31), dg = (int)(pal[i] >> 5 & 31) - (int)(c >> 5 & 31), db = (int)(pal[i] >> 10) - (int)(c >> 10);
      unsigned d = (unsigned)(dr * dr + dg * dg + db * db);
      if (d < best) { best = d; idx = i; }
    }
    goto found;
  }
  idx = (unsigned)fr;
  taken[idx] = 1;
  pal[idx] = c;
  pal_new = 1;
  STATS->pal_used++;
found:
  cache_c[cache_next] = in;
  cache_i[cache_next] = (uint8_t)idx;
  cache_ok[cache_next] = 1;
  cache_next = (cache_next + 1) & 3;
  return idx;
}

void scr_dirty(int y0, int y1) {
  if (y0 < 0) y0 = 0;
  if (y1 > SCR_H) y1 = SCR_H;
  if (y0 >= y1) return;
  for (unsigned p = 0; p < 2; p++) {
    if (lo[p] >= hi[p]) { lo[p] = y0; hi[p] = y1; continue; }
    if (y0 < lo[p]) lo[p] = y0;
    if (y1 > hi[p]) hi[p] = y1;
  }
}

#ifdef GBT_PORT
void scr_mode(void) {
  unsigned ime = port_irq_off();
  port_palette(pal);
  pal_new = 0;
  port_irq_restore(ime);
}

void scr_present(void) {
  if (flip_pending) return;
  unsigned h = port_page_shown() ^ 1;                     /* the hidden page */
  if (lo[h] >= hi[h]) return;
  port_copy(h, (unsigned)lo[h], (unsigned)hi[h], scr);
  lo[h] = SCR_H_MAX;
  hi[h] = 0;
  flip_pending = 1;
  STATS->presents++;
}

void scr_vblank(void) {                                   /* (the port's refresh, under port_irq_off) */
  if (!flip_pending) return;
  if (pal_new) {
    port_palette(pal);
    pal_new = 0;
  }
  port_flip();
  flip_pending = 0;
}
#else
void scr_mode(void) {
  /* Only once, into the mode: afterwards only the VBlank interrupt changes
   * the register (a read and write here with that interrupt in between put
   * the earlier page back: the screen before showed again for a moment). */
  if ((R16(REG_DISPCNT) & 0x0f07) == 0x0404) return;   /* (bit 7, the blank, is left out: set until the first flip) */
  uint16_t ime = R16(REG_IME);
  R16(REG_IME) = 0;
  for (unsigned i = 0; i < 256; i++) BG_PAL[i] = pal[i];  /* (both pages are copied: all rows start changed) */
  pal_new = 0;
  /* Blanked (white) until the first finished page is flipped in, as gbamp3
   * does: the empty pages would show for a moment as a black screen. */
  R16(REG_DISPCNT) = (uint16_t)(0x0484 | (R16(REG_DISPCNT) & 0x10));   /* mode 4, BG2, the page shown, blanked */
  R16(REG_IME) = ime;
}

void scr_present(void) {
  if (flip_pending) return;
  unsigned h = (R16(REG_DISPCNT) >> 4 & 1) ^ 1;           /* the hidden page */
  if (lo[h] >= hi[h]) return;
  for (unsigned y = (unsigned)lo[h]; y < (unsigned)hi[h]; y += CHUNK_ROWS) {
    unsigned n = (unsigned)hi[h] - y < CHUNK_ROWS ? (unsigned)hi[h] - y : CHUNK_ROWS;
    R32(0x040000D4) = (uint32_t)(scr + y * 240);
    R32(0x040000D8) = (uint32_t)(PAGE(h) + y * 60);
    R32(0x040000DC) = 0x84000000u | (n * 60);             /* 32-bit, now */
  }
  lo[h] = 160;
  hi[h] = 0;
  flip_pending = 1;
  STATS->presents++;
}

IWRAM_CODE void scr_vblank(void) {
  if (!flip_pending) return;
  if (pal_new) {
    for (unsigned i = 0; i < 256; i++) BG_PAL[i] = pal[i];
    pal_new = 0;
  }
  R16(REG_DISPCNT) = (uint16_t)((R16(REG_DISPCNT) ^ 0x10) & ~0x80u);
  flip_pending = 0;
}
#endif
