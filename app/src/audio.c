/* Halim Jarrar, 2026. GPL-3.0-or-later.
 * DirectSound A + B playback and the interrupt handler (gbamp3's scheme, as in
 * the Phase 0 test ROM): timer 0 runs at the sample rate, timer 1 counts 16
 * of its overflows and raises an interrupt that writes the next 16 samples
 * into FIFO A and FIFO B by CPU (7 FIFO words each at most). 2.0: a sample
 * is two signed 8-bit halves, one per FIFO, both channels at 100%: their sum
 * is a 9-bit sample over the whole output range (1.x: FIFO A alone, 8 bits,
 * half the range). The ring is filled by the
 * demuxer (stream.c). When the ring is short the interrupt plays 16 zeros,
 * counts an underrun and remembers the debt; the demuxer then drops as many
 * samples, so the sound stays in step with the picture. audio_wr_abs maps
 * ring positions to sound positions, which the player uses to start the
 * sound in step with the picture after a seek or a pause, and to write the
 * ring again when the Volume Boost changes. A refill interrupt that comes
 * a whole refill late (interrupts were off that long: a card driver, the
 * Omega's kernel) means the hardware played on without those samples: the
 * handler skips them (timed by the cycle counter, timers 2 + 3), so the
 * sound stays in step with the picture instead of falling behind for good.
 * The handler and everything it touches is in RAM: it runs while the
 * EZ-Flash Omega maps its kernel over the ROM. */
#include <string.h>
#include "audio.h"
#include "screen.h"
#include "input.h"
#include "hw.h"
#include "stats.h"
#include "clock.h"

#define AMASK (AUDIO_RING - 1u)
/* The first 16 samples are mirrored behind the end: the interrupt reads 16
 * samples (4 words) from any multiple of 4, also across the ring's end. */
static int8_t aring[AUDIO_RING + 16] __attribute__((aligned(4)));
static int8_t bring[AUDIO_RING + 16] __attribute__((aligned(4)));
volatile uint32_t audio_wr, audio_rd, audio_debt;
volatile uint32_t vblank_count;
volatile uint32_t keys_now, keys_seen;     /* keys at the last VBlank; keys seen down since input_frame (input.c) */
#ifdef GBV_KEY_LATCH
static volatile uint32_t keys_edges;        /* test build: Phase 1's latch */
#endif
uint32_t audio_wr_abs;
static volatile uint32_t audio_on;
static uint32_t refill_due, refill_period;   /* cycle counter at the next refill; 16 samples of cycles */

IWRAM_CODE void irq_handler(void) {
  unsigned f = R16(REG_IF) & R16(REG_IE);
  if (f & IRQ_TIMER1) {
    /* refills that never came: timer 1 overflowed again while its interrupt waited */
    uint32_t now = cycles(), lost = 0;
    while ((int32_t)(now - refill_due) >= (int32_t)refill_period) { refill_due += refill_period; lost += 16; }
    refill_due += refill_period;
#ifdef GBV_NO_REFILL_FIX
    lost = 0;                                     /* test build: lost refills not made up */
#endif
    if (lost) {
      STATS->refills_lost += lost / 16;
      STATS->audio_played += lost;
      uint32_t q = (audio_wr - audio_rd) & ~3u;   /* (the read position stays a multiple of 4) */
      if (lost <= q) audio_rd += lost;
      else { audio_debt += lost - q; audio_rd += q; }
    }
    uint32_t rd = audio_rd;
    if (audio_wr - rd >= 16) {
      const uint32_t *s = (const uint32_t *)(aring + (rd & AMASK));
      R32(REG_FIFO_A) = s[0]; R32(REG_FIFO_A) = s[1]; R32(REG_FIFO_A) = s[2]; R32(REG_FIFO_A) = s[3];
      s = (const uint32_t *)(bring + (rd & AMASK));
      R32(REG_FIFO_B) = s[0]; R32(REG_FIFO_B) = s[1]; R32(REG_FIFO_B) = s[2]; R32(REG_FIFO_B) = s[3];
      audio_rd = rd + 16;
    } else {
      R32(REG_FIFO_A) = 0; R32(REG_FIFO_A) = 0; R32(REG_FIFO_A) = 0; R32(REG_FIFO_A) = 0;
      R32(REG_FIFO_B) = 0; R32(REG_FIFO_B) = 0; R32(REG_FIFO_B) = 0; R32(REG_FIFO_B) = 0;
      audio_debt += 16;
      STATS->underruns++;
      STATS->underrun_samples += 16;
    }
    STATS->audio_played += 16;
    uint32_t raw = ~R16(REG_KEYINPUT) & 0x3FFu;   /* 4.1: debounced (input.h) */
    keys_seen |= (raw == keys_db_state && raw == keys_db_raw) ? raw : keys_debounce(raw);  /* a tap between two frames (input.c) */
  }
  if (f & IRQ_TIMER3) clock_epochs++;              /* gbatime: the clock's turns (clock.h) */
  if (f & IRQ_VBLANK) {
    scr_vblank();                                 /* gbatime: the page switch (screen.h) */
    STATS->vbl_now = ++vblank_count;
    uint32_t k = ~R16(REG_KEYINPUT) & 0x3FFu;
    if (k != keys_db_state || k != keys_db_raw) k = keys_debounce(k);   /* 4.1: debounced (input.h) */
#ifdef GBV_KEY_LATCH
    keys_edges |= k & ~keys_now;
#endif
    keys_seen |= k;
    keys_now = k;
  }
  R16(REG_IF) = (uint16_t)f;
  R16(BIOS_IF) |= (uint16_t)f;
  STATS->irq_count++;
}

#ifdef GBV_KEY_LATCH
unsigned keys_take_edges(void) {
  uint16_t ime = R16(REG_IME);
  R16(REG_IME) = 0;
  unsigned p = keys_edges;
  keys_edges = 0;
  R16(REG_IME) = ime;
  return p;
}
#endif

void audio_reset(uint32_t abs) {
  audio_stop();
  audio_wr = audio_rd = audio_debt = 0;
  audio_wr_abs = abs;
}

int audio_running(void) { return audio_on; }
/* 32 samples are kept unwritten behind the read position: audio_stop gives
 * the read position back by what the FIFO still held. */
unsigned audio_space(void) { return AUDIO_RING - 32u - (audio_wr - audio_rd); }
unsigned audio_queued(void) { return audio_wr - audio_rd; }
uint32_t audio_abs_rd(void) { return audio_wr_abs - (audio_wr - audio_rd); }

IWRAM_CODE void audio_push(const int8_t *s, const int8_t *sb, unsigned n, uint32_t abs_end) {
  unsigned debt = audio_debt;   /* only grows in the IRQ; dropping is safe */
  if (debt) {
    unsigned k = debt < n ? debt : n;
    uint16_t ime = R16(REG_IME);
    R16(REG_IME) = 0;
    audio_debt -= k;
    R16(REG_IME) = ime;
    s += k;
    sb += k;
    n -= k;
  }
  uint32_t w = audio_wr;
  if (n > audio_space()) { STATS->audio_dropped += n - audio_space(); n = audio_space(); }
  /* two block copies (to the ring's end, then from its start), and the
   * first 16 samples mirrored behind the end when they were written */
  unsigned a = w & AMASK, first = AUDIO_RING - a < n ? AUDIO_RING - a : n;
  memcpy(aring + a, s, first);
  memcpy(bring + a, sb, first);
  if (n > first) { memcpy(aring, s + first, n - first); memcpy(bring, sb + first, n - first); }
  if (a < 16 || n > first) { memcpy(aring + AUDIO_RING, aring, 16); memcpy(bring + AUDIO_RING, bring, 16); }
  audio_wr = w + n;
  audio_wr_abs = abs_end;
}

void audio_align(uint32_t abs) {
  uint32_t rd_abs = audio_abs_rd();
  int32_t d = (int32_t)(abs - rd_abs);
  d = (d + 2) & ~3;              /* the read position stays a multiple of 4 (within 2 samples) */
  if (d <= 0) return;                              /* (never before the read position) */
  if ((uint32_t)d <= audio_queued()) { audio_rd += (uint32_t)d; return; }
  audio_debt += (uint32_t)d - audio_queued();     /* the demuxer drops the rest */
  audio_wr = audio_rd;
}

int audio_cut(uint32_t abs) {
  int32_t back = (int32_t)(audio_wr_abs - abs);
  if (back <= 0) return 1;
  if (audio_debt || (uint32_t)back > audio_queued()) return 0;
  uint32_t nw = audio_wr - (uint32_t)back;
  if (audio_on && (int32_t)(nw - audio_rd) < 64) return 0;   /* the interrupt may be reading there */
  audio_wr = nw;
  audio_wr_abs = abs;
  return 1;
}

void audio_start(unsigned reload) {
  if (!reload || audio_on) return;
  R16(REG_SOUNDCNT_X) = 0x0080;                 /* sound on */
  R16(REG_SOUNDCNT_L) = 0;
  R16(REG_SOUNDCNT_H) = 0xBB0E;                 /* DMG 100%, FIFO A and B 100%, left + right, timer 0, reset */
  /* 28 samples first (gbamp3: 16 + 12): the interrupt after 16 refills 16,
   * so 12 samples of slack remain and at most 7 words are in the FIFO */
  uint32_t rd = audio_rd;
  for (unsigned j = 0; j < 28; j += 4) {
    uint32_t v = 0, w = 0;
    if (audio_wr - rd >= 4) {
      const int8_t *p = aring + (rd & AMASK), *q = bring + (rd & AMASK);
      v = (uint8_t)p[0] | (uint8_t)p[1] << 8 | (uint8_t)p[2] << 16 | (uint32_t)(uint8_t)p[3] << 24;
      w = (uint8_t)q[0] | (uint8_t)q[1] << 8 | (uint8_t)q[2] << 16 | (uint32_t)(uint8_t)q[3] << 24;
      rd += 4;
    }
    R32(REG_FIFO_A) = v;
    R32(REG_FIFO_B) = w;
  }
  audio_rd = rd;
  R16(REG_TM1CNT) = (uint16_t)-16;
  R16(REG_TM1CNT + 2) = 0x00C4;                 /* cascade, IRQ, on */
  R16(REG_TM0CNT) = (uint16_t)(65536u - reload);
  refill_period = 16u * reload;
  refill_due = cycles() + refill_period;        /* the first refill: 16 samples from now */
  R16(REG_TM0CNT + 2) = 0x0080;
  uint16_t ime = R16(REG_IME);
  R16(REG_IME) = 0;
  R16(REG_IE) |= IRQ_TIMER1;
  R16(REG_IME) = ime;
  audio_on = 1;
}

void audio_stop(void) {
  if (!audio_on) return;
  uint16_t ime = R16(REG_IME);
  R16(REG_IME) = 0;
  R16(REG_TM0CNT + 2) = 0;
  /* Samples handed to the FIFO but not played yet go back to the ring, so
   * the sound position is what was heard: 28 after each refill, less those
   * timer 1 has counted since (12 less when its interrupt is still due). */
  unsigned played = (uint16_t)(R16(REG_TM1CNT) + 16u) & 15u;
  unsigned in_fifo = (R16(REG_IF) & IRQ_TIMER1) ? 12u - played : 28u - played;
  if (played > 12u && (R16(REG_IF) & IRQ_TIMER1)) in_fifo = 0;
  if (!audio_debt) audio_rd -= (in_fifo + 2u) & ~3u;   /* (the read position stays a multiple of 4) */
  R16(REG_TM1CNT + 2) = 0;
  R16(REG_IE) &= (uint16_t)~IRQ_TIMER1;
  R16(REG_IF) = IRQ_TIMER1;
  R16(REG_SOUNDCNT_H) = 0x8802;                 /* reset FIFO A and B */
  R16(REG_SOUNDCNT_X) = 0;
  R16(REG_IME) = ime;
  audio_on = 0;
}
