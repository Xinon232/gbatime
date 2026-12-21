/* halimj, 2026. GPL-3.0-or-later.
 * gbatime on the DS and 3DS: the parts of the GBA that the app's code
 * expects and that the consoles do not have as such (after gbawiki's
 * port_wiki.c and gbavideo's port_gbv.c).
 * - The refresh: port_refresh() runs about 60 times a second (port_nds.c,
 *   port_3ds.c) and does what the GBA's VBlank interrupt did (audio.c
 *   irq_handler): the page switch, vblank_count, the keys.
 * - Sound (audio.h, in place of audio.c): the same ring and positions, in
 *   16 bits; sound_fn hands 16 samples at a time to the console (port.h),
 *   as the GBA's timer 1 interrupt filled its FIFOs. The alarm is mono:
 *   left = right = a + b.
 * - The real-time clock (rtc.h): the console's own (time()).
 * - Stubs for the GBA's cart drivers and IWRAM overlays. */
#include <string.h>
#include <time.h>
#include "port.h"
#include "audio.h"
#include "hw.h"
#include "input.h"
#include "iwov.h"
#include "rtc.h"
#include "screen.h"
#include "stats.h"

struct gbv_stats port_stats;
char port_stats_text[256];

/* ---- GBA cart parts the consoles do not have ---- */
static unsigned iwov;
void iwov_use(unsigned which) { iwov = which; }
unsigned iwov_now(void) { return iwov; }

/* ---- the console's clock (Settings, General: Real-Time Clock) ---- */
int rtc_read(struct rtc_time *t) {
  time_t now = time(0);
  struct tm tm;
  if (now <= 0 || !gmtime_r(&now, &tm)) return RTC_NONE;
  if (tm.tm_year + 1900 < 2000 || tm.tm_year + 1900 > 2099) return RTC_NOT_SET;
  t->year = (uint16_t)(tm.tm_year + 1900);
  t->month = (uint8_t)(tm.tm_mon + 1);
  t->day = (uint8_t)tm.tm_mday;
  t->hour = (uint8_t)tm.tm_hour;
  t->minute = (uint8_t)tm.tm_min;
  t->second = (uint8_t)tm.tm_sec;
  return RTC_OK;
}
int rtc_write(const struct rtc_time *t) { (void)t; return -1; }   /* (the system settings set it) */

/* ---- the refresh ---- */
volatile uint32_t vblank_count, keys_now, keys_seen;
void port_refresh(void) {
  scr_vblank();
  STATS->vbl_now = ++vblank_count;
  uint32_t k = port_keys();
  if (k != keys_db_state || k != keys_db_raw) k = keys_debounce(k);
  keys_seen |= k;
  keys_now = k;
  STATS->irq_count++;
}
unsigned keys_take_edges(void) { return 0; }

/* ---- sound (audio.h) ---- */
#define AMASK (AUDIO_RING - 1u)
static int16_t ringL[AUDIO_RING], ringR[AUDIO_RING];
static unsigned audio_lr;
void audio_set_stereo(unsigned on) { audio_lr = on; }
volatile uint32_t audio_wr, audio_rd, audio_debt;
uint32_t audio_wr_abs;
static volatile uint32_t audio_on;

static void sound_fn(void) {
  uint32_t rd = audio_rd;
  if (audio_wr - rd >= 16) {
    port_audio_put(ringL, ringR, rd & AMASK);
    audio_rd = rd + 16;
  } else {
    static const int16_t z[16];
    port_audio_put(z, z, 0);
    audio_debt += 16;
    STATS->underruns++;
    STATS->underrun_samples += 16;
  }
  STATS->audio_played += 16;
}

void audio_reset(uint32_t abs) {
  audio_stop();
  audio_wr = audio_rd = audio_debt = 0;
  audio_wr_abs = abs;
}
int audio_running(void) { return audio_on; }
unsigned audio_space(void) { return AUDIO_RING - 32u - PORT_LEAD - (audio_wr - audio_rd); }
unsigned audio_queued(void) { return audio_wr - audio_rd; }
uint32_t audio_abs_rd(void) { return audio_wr_abs - (audio_wr - audio_rd); }

void audio_push(const gbv_smp *a, const gbv_smp *b, unsigned n, uint32_t abs_end) {
  unsigned debt = audio_debt;
  if (debt) {
    unsigned k = debt < n ? debt : n;
    unsigned ime = port_irq_off();
    audio_debt -= k;
    port_irq_restore(ime);
    a += k; b += k; n -= k;
  }
  uint32_t w = audio_wr;
  int sp = (int)audio_space();
  if (sp < 0) sp = 0;
  if (n > (unsigned)sp) { STATS->audio_dropped += n - (unsigned)sp; n = (unsigned)sp; }
  for (unsigned i = 0; i < n; i++) {
    unsigned p = (w + i) & AMASK;
    if (audio_lr) { ringL[p] = a[i]; ringR[p] = b[i]; continue; }
    int v = a[i] + b[i];
    ringL[p] = ringR[p] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
  }
  audio_wr = w + n;
  audio_wr_abs = abs_end;
}

void audio_align(uint32_t abs) {
  uint32_t rd_abs = audio_abs_rd();
  int32_t d = (int32_t)(abs - rd_abs);
  d = (d + 8) & ~15;
  if (d <= 0) return;
  if ((uint32_t)d <= audio_queued()) { audio_rd += (uint32_t)d; return; }
  audio_debt += (uint32_t)d - audio_queued();
  audio_wr = audio_rd;
}

int audio_cut(uint32_t abs) {
  int32_t back = (int32_t)(audio_wr_abs - abs);
  if (back <= 0) return 1;
  if (audio_debt || (uint32_t)back > audio_queued()) return 0;
  uint32_t nw = audio_wr - (uint32_t)back;
  if (audio_on && (int32_t)(nw - audio_rd) < 64) return 0;
  audio_wr = nw;
  audio_wr_abs = abs;
  return 1;
}

void audio_start(unsigned reload) {
  if (!reload || audio_on) return;
  port_audio_begin(reload);
  for (unsigned j = 0; j < PORT_LEAD; j += 16) sound_fn();   /* a lead ahead of the hardware */
  audio_on = 1;
  port_audio_run(reload, sound_fn);
}

void audio_stop(void) {
  if (!audio_on) return;
  unsigned ime = port_irq_off();
  unsigned back = port_audio_delay();
  port_audio_halt();
  if (!audio_debt && back <= audio_rd) audio_rd -= back & ~15u;   /* what was handed on but not heard goes back */
  audio_on = 0;
  port_irq_restore(ime);
}
