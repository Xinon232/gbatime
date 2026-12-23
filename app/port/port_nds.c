/* halimj, 2026. GPL-3.0-or-later.
 * gbatime for the Nintendo DS (DS, DS Lite, DSi; 3DS in DS mode) on
 * BlocksDS (libnds); after gbawiki's and gbavideo's port_nds.c.
 * - Picture: the main 2D engine's BG2 as a 256 x 192 8-bit bitmap with two
 *   pages (VRAM 0 and 64 KiB), switched at the VBlank, as the GBA's mode 4.
 * - Screen: the bottom one at first; hold X 1 s: the top one (again: back);
 *   remembered in /gbatime/SCREEN.NDS. The other screen's light is off.
 * - Lid closed: the screens off and the keys ignored until it opens; the
 *   console does not sleep, so the clock, the alarms and the sound go on.
 * - Sound: 16 bits, timer 0 every 16 samples (gbamp3's DS port).
 * - Clock: the DS's real-time clock (time(), port_time.c); the running
 *   time from timers 2 + 3 (port_ms).
 * - SD card: the flashcart's DLDI driver or the DSi SD slot, under the GBA
 *   build's FatFs (gbaSD). */
#include <nds.h>
#include <nds/disc_io.h>
#include <nds/arm9/dldi.h>
#include <string.h>
#include "port.h"
#include "ff.h"
#include "diskio.h"
extern int scr_w, scr_h;

/* ---- time: timers 2 + 3 at 33.5 MHz / 64, times 32 = 16.76 MHz ---- */
static unsigned raw32(void) {   /* 523656 Hz */
  unsigned h, l, h2;
  do { h = TIMER3_DATA; l = TIMER2_DATA; h2 = TIMER3_DATA; } while (h != h2);
  return (h << 16) | l;
}
unsigned port_ticks(void) { return raw32() << 5; }
/* ms: the 32-bit count (it turns over every 2.3 hours) made 64 bits wide;
 * read at every refresh, so no turn is missed */
static uint64_t ext_hi;
static unsigned ext_last;
static uint64_t ticks64(void) {
  unsigned ime = REG_IME; REG_IME = 0;
  unsigned r = raw32();
  if (r < ext_last) ext_hi += 1ull << 32;
  ext_last = r;
  uint64_t t = ext_hi | r;
  REG_IME = (uint16_t)ime;
  return t;
}
uint64_t port_ms(void) { return ticks64() * 1000u / (BUS_CLOCK / 64u); }
unsigned port_irq_off(void) { unsigned v = REG_IME; REG_IME = 0; return v; }
void port_irq_restore(unsigned v) { REG_IME = (uint16_t)v; }
static void service(void);
void port_halt(void) { swiWaitForVBlank(); service(); }

/* ---- the pages ---- */
#define PAGE(h) ((uint16_t *)(0x06000000u + (h) * 0x10000u))
static volatile unsigned shown;
void port_copy(unsigned h, unsigned y0, unsigned y1, const uint8_t *src) {
  const uint8_t *s = src + y0 * 256u;
  unsigned n = (y1 - y0) * 256u;
  DC_FlushRange(s, n);
  dmaCopyWords(3, s, (uint8_t *)PAGE(h) + y0 * 256u, n);
}
unsigned port_page_shown(void) { return shown; }
void port_flip(void) { shown ^= 1; REG_BG2CNT = (uint16_t)(BG_BMP8_256x256 | BG_BMP_BASE(shown ? 4 : 0)); }
void port_palette(const uint16_t *pal) { for (unsigned i = 0; i < 256; i++) BG_PALETTE[i] = pal[i]; }

/* ---- screens ---- */
static const unsigned screen_on = 1;
static volatile unsigned lid, top, lit = 1, save_screen, ready;
static void lights(unsigned on) {
  if (on == lit) return;
  lit = on;
  setBrightness(1, on ? 0 : -16);
  unsigned used = top ? PM_BACKLIGHT_TOP : PM_BACKLIGHT_BOTTOM;
  if (on) { powerOn(used); powerOff((PM_BACKLIGHT_TOP | PM_BACKLIGHT_BOTTOM) & ~used); }
  else powerOff(PM_BACKLIGHT_TOP | PM_BACKLIGHT_BOTTOM);
}
static void show_screen(void) {
  if (top) lcdMainOnTop(); else lcdMainOnBottom();
  lit = 2;
  lights(screen_on && !lid);
}

/* ---- keys, the lid, the screen switch (the VBlank) ---- */
static volatile unsigned x_frames, x_up;
unsigned port_keys(void) { return lid ? 0 : (~REG_KEYINPUT) & 0x3ffu; }
static void vblank(void) {
  scanKeys();
  unsigned k = keysHeld();
  unsigned closed = (k & KEY_LID) != 0;
  if (closed != lid) { lid = closed; lights(screen_on && !lid); }
  if (!lid) {
    if (k & KEY_X) { x_up = 0; if (x_frames < 60 && ++x_frames == 60 && ready) { top = !top; show_screen(); save_screen = 1; } }
    else if (++x_up >= 6) x_frames = 0;   /* X up for a moment (a worn contact that flickers is not: it would switch back) */
  }
  ticks64();
  port_refresh();
}

/* ---- the screen chosen before: /gbawiki/SCREEN.NDS ---- */
#define SCREEN_FILE "/gbatime/SCREEN.NDS"
void port_ready(void) {
  FIL f; UINT n = 0; char c = 0;
  if (f_open(&f, SCREEN_FILE, FA_READ) == FR_OK) { if (f_read(&f, &c, 1, &n) == FR_OK && n == 1 && c == 't') top = 1; f_close(&f); }
  ready = 1;
  show_screen();
}
static void service(void) {
  if (!save_screen || !ready) return;
  save_screen = 0;
  FIL f; UINT n;
  if (f_open(&f, SCREEN_FILE, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK) { f_write(&f, top ? "top\n" : "bottom\n", top ? 4 : 7, &n); f_close(&f); }
}
int port_width_changed(void) { return 0; }   /* (both DS screens are 256 x 192) */

/* ---- sound (gbamp3's DS port) ---- */
#include "ds_rate.h"
#include "audio.h"
#define HW_N 4096u
static int16_t hwL[HW_N] __attribute__((aligned(32))), hwR[HW_N] __attribute__((aligned(32)));
static unsigned hw_w, running, chL = ~0u, chR = ~0u;
static struct DsRate rs;
static void (*sound_fn)(void);
static void timer0(void) { if (sound_fn) sound_fn(); }
static void flush(unsigned from, unsigned to) {
  if (to > from) { DC_FlushRange(hwL + from, (to - from) * 2); DC_FlushRange(hwR + from, (to - from) * 2); }
  else if (to < from) { flush(from, HW_N); flush(0, to); }
}
void port_audio_put(const int16_t *l, const int16_t *r, unsigned at) {
  unsigned w = ds_rate_put(&rs, l, r, at, AUDIO_RING - 1u, hwL, hwR, hw_w, HW_N - 1);
  flush(hw_w, w); hw_w = w;
}
static void kill(void) {
  if (chL != ~0u) soundKill((int)chL);
  if (chR != ~0u) soundKill((int)chR);
  chL = chR = ~0u;
}
void port_audio_begin(unsigned period) {
  TIMER0_CR = 0; running = 0; kill();
  memset(hwL, 0, sizeof hwL); memset(hwR, 0, sizeof hwR); DC_FlushRange(hwL, sizeof hwL); DC_FlushRange(hwR, sizeof hwR);
  hw_w = 0;
  int dsi = isDSiMode();
  if (period & 0x80000000u) ds_rate_begin(&rs, period & 0xffffffu, dsi);
  else { ds_rate_begin(&rs, (16777216u + period / 2) / period, dsi); ds_rate_clock(&rs, 32u * period); }   /* exactly the picture's clock */
}
void port_audio_run(unsigned period, void (*irq)(void)) {
  (void)period;
  /* the channels count 16.76 MHz cycles: exactly one sample per sample of the mixer */
  unsigned per = rs.mix / 2, freq = (BUS_CLOCK / 2 + per / 2) / per;
  sound_fn = irq;
  int l = soundPlaySample(hwL, SoundFormat_16Bit, sizeof hwL, (u16)freq, 127, 0, true, 0);
  int r = soundPlaySample(hwR, SoundFormat_16Bit, sizeof hwR, (u16)freq, 127, 127, true, 0);
  chL = l < 0 ? ~0u : (unsigned)l; chR = r < 0 ? ~0u : (unsigned)r;
  int slow = rs.t16 > 65535u;
  TIMER0_DATA = (uint16_t)(65536u - (slow ? rs.t16 / 64u : rs.t16));
  TIMER0_CR = TIMER_ENABLE | TIMER_IRQ_REQ | (slow ? TIMER_DIV_64 : TIMER_DIV_1);
  running = 1;
}
void port_audio_halt(void) {
  TIMER0_CR = 0; running = 0;
  memset(hwL, 0, sizeof hwL); memset(hwR, 0, sizeof hwR); DC_FlushRange(hwL, sizeof hwL); DC_FlushRange(hwR, sizeof hwR);
}
unsigned port_audio_delay(void) { return running ? PORT_LEAD : 0; }

/* ---- diskio (FatFs): the DLDI driver or the DSi SD slot (gbavideo's) ---- */
static const DISC_INTERFACE *io;
static uint8_t bounce[512 * 16] __attribute__((aligned(32)));
DSTATUS disk_status(BYTE d) { return d || !io ? STA_NOINIT : 0; }
DSTATUS disk_initialize(BYTE d) {
  if (d) return STA_NOINIT;
  if (io) return 0;
  const DISC_INTERFACE *c = isDSiMode() ? get_io_dsisd() : 0;
  if (c && c->startup() && c->isInserted()) { io = c; return 0; }
#ifdef CARD_ON_ARM7   /* tests: the card read by the ARM7, as with most flashcarts' drivers */
  dldiSetMode(DLDI_MODE_ARM7);
#endif
  c = dldiGetInternal();
  if (c && c->startup() && c->isInserted()) { io = c; return 0; }
  return STA_NOINIT;
}
/* Straight into the caller's buffer only in main RAM and on whole cache lines. The stack is in the
 * ARM9's DTCM (__dtcm_start, 0x02ff4000), which looks like main RAM by its address, but the ARM7 cannot
 * write there, and it is the ARM7 that reads the card with most flashcarts' drivers and in the DSi SD
 * slot: such a buffer kept its old bytes. All others go through bounce. */
extern char __dtcm_start[];
static int direct(const BYTE *b, unsigned n) {
  uintptr_t a = (uintptr_t)b;
  return (a & 31) == 0 && a >= 0x02000000u && a + n * 512u <= (uintptr_t)__dtcm_start;
}
DRESULT disk_read(BYTE d, BYTE *buf, LBA_t sector, UINT count) {
  if (d || !io) return RES_NOTRDY;
  while (count) {
    unsigned n = count > 16 ? 16 : count;
    if (direct(buf, n)) {
      DC_FlushRange(buf, n * 512u);
      if (!io->readSectors((sec_t)sector, n, buf)) return RES_ERROR;
    } else { if (!io->readSectors((sec_t)sector, n, bounce)) return RES_ERROR; memcpy(buf, bounce, n * 512u); }
    buf += n * 512u; sector += n; count -= n;
  }
  return RES_OK;
}
DRESULT disk_write(BYTE d, const BYTE *buf, LBA_t sector, UINT count) {
  if (d || !io) return RES_NOTRDY;
  while (count) {
    unsigned n = count > 16 ? 16 : count;
    memcpy(bounce, buf, n * 512u);
    if (!io->writeSectors((sec_t)sector, n, bounce)) return RES_ERROR;
    buf += n * 512u; sector += n; count -= n;
  }
  return RES_OK;
}
DRESULT disk_ioctl(BYTE d, BYTE cmd, void *buf) {
  if (d || !io) return RES_NOTRDY;
  if (cmd == CTRL_SYNC) return RES_OK;
  if (cmd == GET_SECTOR_SIZE) { *(WORD *)buf = 512; return RES_OK; }
  if (cmd == GET_BLOCK_SIZE) { *(DWORD *)buf = 1; return RES_OK; }
  return RES_PARERR;
}

/* ---- start ---- */
void port_init(void) {
  defaultExceptionHandler();
  disableSleep();
  scr_w = 256; scr_h = 192;
  videoSetMode(MODE_5_2D | DISPLAY_BG2_ACTIVE);
  videoSetModeSub(MODE_0_2D);
  vramSetBankA(VRAM_A_MAIN_BG_0x06000000);
  vramSetBankB(VRAM_B_MAIN_BG_0x06020000);
  BG_PALETTE_SUB[0] = 0;
  REG_BG2CNT = (uint16_t)(BG_BMP8_256x256 | BG_BMP_BASE(0));
  REG_BG2PA = 256; REG_BG2PB = 0; REG_BG2PC = 0; REG_BG2PD = 256; REG_BG2X = 0; REG_BG2Y = 0;
  memset((void *)0x06000000, 0, 0x20000);
  lcdMainOnBottom();
  setBrightness(1, 0); powerOff(PM_BACKLIGHT_TOP); powerOn(PM_BACKLIGHT_BOTTOM);
  TIMER2_CR = 0; TIMER3_CR = 0; TIMER2_DATA = 0; TIMER3_DATA = 0;
  TIMER3_CR = TIMER_ENABLE | TIMER_CASCADE; TIMER2_CR = TIMER_ENABLE | TIMER_DIV_64;
  soundEnable();
  irqSet(IRQ_TIMER0, timer0); irqEnable(IRQ_TIMER0);
  irqSet(IRQ_VBLANK, vblank); irqEnable(IRQ_VBLANK);
}
