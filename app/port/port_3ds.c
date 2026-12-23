/* halimj, 2026. GPL-3.0-or-later.
 * gbatime for the Nintendo 3DS (3DS, 2DS, New 3DS; .3dsx from the Homebrew
 * Launcher or an installed .cia) on libctru; after gbawiki's and gbavideo's
 * port_3ds.c.
 * - Picture: the app's two 8-bit pages and palette in RAM; at each refresh
 *   after a page switch the page shown is drawn on the screen (RGB565).
 * - Screen: the bottom one (320 x 240) at first; hold X 1 s: the top one
 *   (400 x 240); again: back. Remembered in /gbatime/SCREEN.3DS.
 * - Size: "Large" at first (the app draws 266 x 160 on the top screen,
 *   240 x 180 on the bottom one, drawn 1.5 / 1.33 times bigger over the
 *   whole screen: scale3ds.h); hold Y 1 s: "Normal" (every screen pixel
 *   used); again: back. Remembered in SCREEN.3DS (second line).
 * - Lid closed: the screens off and the keys ignored until it opens (no
 *   sleep mode: the clock, the alarms and the sound go on). The system
 *   clock is only read (port_time.c).
 * - Sound: 16 bits through the DSP (gbamp3's 3DS port).
 * - SD card: the 3DS's own (ff_3ds.c), the same /gbatime folder. */
#include <3ds.h>
#include <stdlib.h>
#include <string.h>
#include "port.h"
#include "audio.h"
#include "ff.h"
#include "scale3ds.h"

/* The main thread decodes: AAC (FAAD2) and Opus need more than libctru's 32 KB. */
u32 __stacksize__ = 512 * 1024;
extern int scr_w, scr_h;

#define H 240
static RecursiveLock lock;
unsigned port_irq_off(void) { RecursiveLock_Lock(&lock); return 1; }
void port_irq_restore(unsigned v) { (void)v; RecursiveLock_Unlock(&lock); }
unsigned port_ticks(void) { return (unsigned)(svcGetSystemTick() >> 4); }   /* 268 MHz / 16 */
uint64_t port_ms(void) { return svcGetSystemTick() / (SYSCLOCK_ARM11 / 1000u); }
static LightEvent tick_ev;   /* a refresh: what the GBA's VBlank would wake halt() for */
static void service(void);
void port_halt(void) { LightEvent_WaitTimeout(&tick_ev, 2000000); service(); }   /* (2 ms: the sound wakes it too) */

/* ---- the pages ---- */
static uint8_t page[2][400 * H];
static unsigned page_w[2] = {320, 320}, page_h[2] = {240, 240};
static uint16_t pal565[256];
static volatile unsigned shown, flipped = 1;
static inline uint16_t to565(uint16_t c) { unsigned g = c >> 5 & 31; return (uint16_t)((c & 31) << 11 | g << 6 | (g >> 4) << 5 | (c >> 10 & 31)); }
void port_copy(unsigned h, unsigned y0, unsigned y1, const uint8_t *src) {
  unsigned w = (unsigned)scr_w;
  unsigned ime = port_irq_off();
  if (page_w[h] != w || page_h[h] != (unsigned)scr_h) { page_w[h] = w; page_h[h] = (unsigned)scr_h; y0 = 0; y1 = (unsigned)scr_h; }   /* (the size changed: all of it) */
  memcpy(page[h] + y0 * w, src + y0 * w, (size_t)(y1 - y0) * w);
  port_irq_restore(ime);
}
unsigned port_page_shown(void) { return shown; }
void port_flip(void) { shown ^= 1; flipped = 1; }
void port_palette(const uint16_t *pal) { for (unsigned i = 0; i < 256; i++) pal565[i] = to565(pal[i]); flipped = 1; }

/* ---- screens ---- */
static const unsigned screen_on = 1;
static volatile unsigned lid, top, lit = 1, ready, switch_now, size_now, quit, width_due, large = 1;
static unsigned shown_top;
static gfxScreen_t used(void) { return shown_top ? GFX_TOP : GFX_BOTTOM; }
static void clear_screen(gfxScreen_t s) {
  u16 w = 0, h = 0;
  memset(gfxGetFramebuffer(s, GFX_LEFT, &w, &h), 0, (size_t)w * h * 2);
  gfxFlushBuffers();
}
static void lights(unsigned on) {
  lit = on;
  flipped = 1;
  if (!on) { clear_screen(GFX_TOP); clear_screen(GFX_BOTTOM); }
  u32 mine = shown_top ? GSPLCD_SCREEN_TOP : GSPLCD_SCREEN_BOTTOM;
  GSPLCD_PowerOffBacklight(on ? (GSPLCD_SCREEN_BOTH & ~mine) : GSPLCD_SCREEN_BOTH);
  if (on) GSPLCD_PowerOnBacklight(mine);
}
static void show(void) {
  clear_screen(shown_top ? GFX_BOTTOM : GFX_TOP);
  clear_screen(used());
  lights(screen_on && !lid);
}

/* The page shown on the screen: the framebuffer is turned (column x is
 * 240 pixels, bottom to top). A page narrower than the screen is centred. */
static void draw(void) {
  if (!lit) return;
  unsigned ime = port_irq_off();
  unsigned s = shown, pw = page_w[s], ph = page_h[s];
  unsigned sw = shown_top ? 400u : 320u;
  uint16_t *fb = (uint16_t *)gfxGetFramebuffer(used(), GFX_LEFT, 0, 0);
  if (ph < H && pw < sw) {   /* Large */
    scale_draw(fb, sw, page[s], pw, ph, pal565);
    port_irq_restore(ime);
    gfxFlushBuffers();
    return;
  }
  unsigned x0 = pw < sw ? (sw - pw) / 2 : 0, w = pw < sw ? pw : sw;
  const uint8_t *src = page[s];
  for (unsigned x = 0; x < w; x++) {
    uint16_t *col = fb + (x0 + x) * H;
    const uint8_t *p = src + (H - 1) * pw + x;
    for (unsigned y = 0; y < H; y++, p -= pw) col[y] = pal565[*p];
  }
  port_irq_restore(ime);
  gfxFlushBuffers();
}

/* ---- the refresh: about 60 a second ---- */
#define REFRESH_SYSTICKS (280896ull * 16u)
static void refresh_thread(void *arg) {
  (void)arg;
  u64 next = svcGetSystemTick() + REFRESH_SYSTICKS;
  while (!quit) {
    s64 wait = (s64)(next - svcGetSystemTick());
    if (wait > 0) svcSleepThread(wait * 1000000000ll / SYSCLOCK_ARM11);
    next += REFRESH_SYSTICKS;
    if ((s64)(svcGetSystemTick() - next) > (s64)REFRESH_SYSTICKS * 4) next = svcGetSystemTick() + REFRESH_SYSTICKS;   /* (after HOME) */
    port_irq_off();
    port_refresh();
    unsigned d = flipped;
    flipped = 0;
    port_irq_restore(1);
    LightEvent_Signal(&tick_ev);
    if (d) draw();
  }
}

/* ---- keys, lid, the screen switch: a thread looks every 8 ms ---- */
static volatile unsigned keys_now3, x_ms, x_up, y_ms;
static u64 x_at, y_at;
static unsigned gba_keys(u32 h) {
  unsigned k = h & 0x3ff;   /* A B SELECT START RIGHT LEFT UP DOWN R L: the GBA's bits (+Circle Pad) */
  if (h & KEY_CPAD_RIGHT) k |= 16;
  if (h & KEY_CPAD_LEFT) k |= 32;
  if (h & KEY_CPAD_UP) k |= 64;
  if (h & KEY_CPAD_DOWN) k |= 128;
  return k;
}
static int lid_closed(void) { u8 open = 1; return R_SUCCEEDED(PTMU_GetShellState(&open)) && !open; }
static volatile unsigned lid_change;
static void watch(void *arg) {
  (void)arg;
  while (!quit) {
    svcSleepThread(8000000);
    hidScanInput();
    u32 h = hidKeysHeld();
    unsigned closed = lid_closed();
    if (closed != lid) { lid = closed; lid_change = 1; }
    if (lid) { keys_now3 = 0; x_ms = y_ms = 0; continue; }
    keys_now3 = gba_keys(h);
    u64 now = svcGetSystemTick();
    if (h & KEY_X) { x_up = 0; if (!x_ms) x_at = now, x_ms = 1; else if (x_ms == 1 && now - x_at >= SYSCLOCK_ARM11 && ready) { x_ms = 2; switch_now = 1; } }
    else if (++x_up >= 12) x_ms = 0;   /* X up for a moment (a worn contact that flickers is not: it would switch back) */
  }
}
unsigned port_keys(void) { return lid ? 0 : keys_now3; }

int port_width_changed(void) {
  if (!width_due) return 0;
  width_due = 0;
  unsigned ime = port_irq_off();
  scr_w = large ? (int)large_w(shown_top) : shown_top ? 400 : 320;
  scr_h = large ? (int)large_h(shown_top) : 240;
  port_irq_restore(ime);
  return 1;
}

/* ---- the screen chosen before: /gbawiki/SCREEN.3DS ---- */
#define SCREEN_FILE "/gbatime/SCREEN.3DS"
static void save_screen(void) {
  FIL f; UINT n;
  if (f_open(&f, SCREEN_FILE, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK) {
    f_write(&f, top ? "top\n" : "bottom\n", top ? 4 : 7, &n);
    f_write(&f, large ? "large\n" : "normal\n", large ? 6 : 7, &n);
    f_close(&f);
  }
}
static void use_screen(unsigned t) { top = t; shown_top = t; width_due = 1; show(); }
void port_ready(void) {
  FIL f; UINT n = 0; char c[16] = {0};
  if (f_open(&f, SCREEN_FILE, FA_READ) == FR_OK) {   /* "top" / "bottom" (then "large": always, no Normal size) */
    if (f_read(&f, c, sizeof c - 1, &n) == FR_OK && n) { top = c[0] == 't'; }
    f_close(&f);
  }
  use_screen(top);
  ready = 1;
}
static volatile unsigned restore;
static aptHookCookie cookie;
static void hook(APT_HookType t, void *p) { (void)p; if (t == APTHOOK_ONWAKEUP || t == APTHOOK_ONRESTORE) restore = 1; }
static void leave(void);
/* Main loop (halt): HOME Menu, the lid, the screen switch. */
static void service(void) {
  if (!aptMainLoop()) leave();
  if (restore) { restore = 0; show(); }   /* the system turns both backlights on */
  if (lid_change) { lid_change = 0; lights(screen_on && !lid); }
  if (switch_now) { switch_now = 0; use_screen(!top); save_screen(); }
  if (size_now) { size_now = 0; large = !large; use_screen(top); save_screen(); }
}

/* ---- sound (gbamp3's 3DS port) ---- */
#define NBUF 4
#define BUF_N 256u
static int16_t *pcm;   /* NBUF x BUF_N stereo samples, in linear memory */
static ndspWaveBuf wb[NBUF];
static unsigned dsp_ok, running, fill_buf, fill_pos, period_now;
static uint64_t clock_at, clock_done;   /* without the DSP: samples due by the clock */
static void (*sound_fn)(void);
static LightEvent wake_ev;
static float hz_of(unsigned p) { return p & 0x80000000u ? (float)(p & 0xffffffu) : (float)SYSCLOCK_ARM11 / 16.0f / (float)p; }
static int16_t silent[BUF_N * 2];
static void dsp_frame(void *p) { (void)p; LightEvent_Signal(&wake_ev); }
void port_audio_put(const int16_t *l, const int16_t *r, unsigned at) {
  int16_t *d = (dsp_ok ? pcm + fill_buf * BUF_N * 2 : silent) + fill_pos * 2;
  for (unsigned i = 0; i < 16; i++) { unsigned p = (at + i) & (AUDIO_RING - 1u); d[2 * i] = l[p]; d[2 * i + 1] = r[p]; }
  fill_pos += 16;
}
static void fill(void) {
  fill_pos = 0;
  port_irq_off();
  while (running && fill_pos < BUF_N) sound_fn();
  if (fill_pos < BUF_N && dsp_ok) memset(pcm + (fill_buf * BUF_N + fill_pos) * 2, 0, (BUF_N - fill_pos) * 4);
  port_irq_restore(1);
}
static void queue(unsigned b) {
  DSP_FlushDataCache(pcm + b * BUF_N * 2, BUF_N * 4);
  wb[b].data_pcm16 = pcm + b * BUF_N * 2; wb[b].nsamples = BUF_N; wb[b].looping = false;
  ndspChnWaveBufAdd(0, &wb[b]);
}
static void sound_thread(void *arg) {
  (void)arg;
  while (!quit) {
    LightEvent_WaitTimeout(&wake_ev, 4000000);
    if (!running) continue;
    if (dsp_ok) {
      for (unsigned k = 0; k < NBUF && running; k++) {
        unsigned b = fill_buf;
        if (wb[b].status != NDSP_WBUF_DONE && wb[b].status != NDSP_WBUF_FREE) break;
        fill(); if (!running && !fill_pos) break;
        queue(b); fill_buf = (b + 1) % NBUF;
      }
    } else {
      uint64_t due = (uint64_t)((double)(svcGetSystemTick() - clock_at) * hz_of(period_now) / SYSCLOCK_ARM11);
      while (running && clock_done + BUF_N <= due) { fill_buf = 0; fill(); clock_done += BUF_N; }
    }
    LightEvent_Signal(&tick_ev);
  }
}
void port_audio_begin(unsigned period) {
  port_irq_off();
  running = 0;
  if (dsp_ok) { ndspChnWaveBufClear(0); for (unsigned i = 0; i < NBUF; i++) wb[i].status = NDSP_WBUF_FREE; }
  fill_buf = 0; fill_pos = 0; period_now = period ? period : 512;
  port_irq_restore(1);
}
void port_audio_run(unsigned period, void (*irq)(void)) {
  port_irq_off();
  sound_fn = irq; period_now = period;
  if (dsp_ok) {
    ndspChnReset(0); ndspChnSetInterp(0, NDSP_INTERP_POLYPHASE);
    ndspChnSetRate(0, hz_of(period));   /* the refresh's clock */
    ndspChnSetFormat(0, NDSP_FORMAT_STEREO_PCM16);
    float mix[12] = {1.0f, 1.0f}; ndspChnSetMix(0, mix);
    running = 1;
    while (fill_pos < BUF_N && running) sound_fn();   /* the first buffer: the lead, filled up */
    if (fill_pos < BUF_N) memset(pcm + fill_pos * 2, 0, (BUF_N - fill_pos) * 4);
    queue(0); fill_buf = 1;
  } else {
    running = 1; clock_at = svcGetSystemTick(); clock_done = 0;
  }
  port_irq_restore(1);
  LightEvent_Signal(&wake_ev);
}
void port_audio_halt(void) {
  running = 0;
  if (dsp_ok) ndspChnWaveBufClear(0);
}
/* Samples taken from the ring but not heard yet: the buffers queued, less what of the first has played. */
unsigned port_audio_delay(void) {
  if (!running) return 0;
  if (!dsp_ok) return BUF_N;
  unsigned n = 0;
  for (unsigned i = 0; i < NBUF; i++) if (wb[i].status == NDSP_WBUF_QUEUED || wb[i].status == NDSP_WBUF_PLAYING) n += BUF_N;
  unsigned pos = ndspChnGetSamplePos(0);
  return n > pos ? n - pos : 0;
}

/* ---- start and end ---- */
static Thread th_sound, th_watch, th_refresh;
static void leave(void) {
  quit = 1; running = 0;
  Thread t[3] = {th_refresh, th_sound, th_watch};
  for (unsigned i = 0; i < 3; i++) if (t[i]) { threadJoin(t[i], U64_MAX); threadFree(t[i]); }
  if (dsp_ok) { ndspChnWaveBufClear(0); ndspExit(); }
  GSPLCD_PowerOnBacklight(GSPLCD_SCREEN_BOTH);
  aptUnhook(&cookie); ptmuExit(); gspLcdExit(); gfxExit();
  exit(0);
}
/* The sound processor's firmware: the card's own (3ds/dspfirm.cdc), else OpenDSP's. */
extern const u8 opendsp_firmware[];
extern const u32 opendsp_firmware_size;
static Result sound_init(void) {
  Result r = ndspInit();
  if (R_SUCCEEDED(r)) return r;
  ndspUseComponent(opendsp_firmware, opendsp_firmware_size, 0xFF, 0xFF);
  return ndspInit();
}

void port_init(void) {
  RecursiveLock_Init(&lock);
  LightEvent_Init(&wake_ev, RESET_ONESHOT);
  LightEvent_Init(&tick_ev, RESET_ONESHOT);
  gfxInit(GSP_RGB565_OES, GSP_RGB565_OES, false);
  gfxSetDoubleBuffering(GFX_TOP, false); gfxSetDoubleBuffering(GFX_BOTTOM, false);
  gspLcdInit(); ptmuInit();
  aptSetSleepAllowed(false);   /* the lid only turns the screens off */
  aptHook(&cookie, hook, 0);
  scr_w = (int)large_w(0); scr_h = (int)large_h(0);
  clear_screen(GFX_TOP); clear_screen(GFX_BOTTOM);
  GSPLCD_PowerOffBacklight(GSPLCD_SCREEN_TOP); GSPLCD_PowerOnBacklight(GSPLCD_SCREEN_BOTTOM);
  pcm = linearAlloc(NBUF * BUF_N * 4);
  dsp_ok = pcm && R_SUCCEEDED(sound_init());
  if (dsp_ok) { ndspSetOutputMode(NDSP_OUTPUT_STEREO); ndspSetCallback(dsp_frame, 0); }
  s32 prio = 0x30; svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
  th_sound = threadCreate(sound_thread, 0, 16 * 1024, prio - 3, -2, false);   /* above the app: like an interrupt */
  th_refresh = threadCreate(refresh_thread, 0, 16 * 1024, prio - 2, -2, false);
  th_watch = threadCreate(watch, 0, 8 * 1024, prio - 1, -2, false);
}
