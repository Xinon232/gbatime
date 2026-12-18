/* halimj, 2026. GPL-3.0-or-later. The clock (clock.h). */
#include "clock.h"
#include "hw.h"
#include "stats.h"

volatile uint32_t clock_epochs;
int clock_is_set;
static int64_t offset_ms;          /* time of day = running time + offset (mod a day) */
static int corr;                   /* seconds per day */
static int64_t base_raw, base_run; /* 6.1: the running time at the last change of the correction */

#ifdef GBT_PORT
/* The DS and 3DS (app/port): the console's own counter in ms (port_ms),
 * as cycles of 2^24 a second, so the rest is the GBA's. */
void clock_init(void) {}
uint64_t clock_cycles(void) {
  uint64_t ms = port_ms();
  return (ms / 1000u << 24) + (ms % 1000u << 24) / 1000u;
}
#else
void clock_init(void) {
  R16(REG_TM2CNT + 2) = 0;
  R16(REG_TM3CNT + 2) = 0;
  R16(REG_TM2CNT) = 0;
  R16(REG_TM3CNT) = 0;
  clock_epochs = 0;
  R16(REG_TM3CNT + 2) = 0x00C4;                    /* cascade, IRQ (each 2^32 cycles), on */
  R16(REG_TM2CNT + 2) = 0x0080;                    /* every cycle */
  uint16_t ime = R16(REG_IME);
  R16(REG_IME) = 0;
  R16(REG_IE) |= IRQ_TIMER3;
  R16(REG_IME) = ime;
}

uint64_t clock_cycles(void) {
  uint16_t ime = R16(REG_IME);
  R16(REG_IME) = 0;
  uint32_t c = cycles(), e = clock_epochs;
  /* an overflow whose interrupt has not been taken yet: the counter has
   * started again (small), the turn is not counted yet */
  if ((R16(REG_IF) & IRQ_TIMER3) && c < 0x80000000u) e++;
  R16(REG_IME) = ime;
  return (uint64_t)e << 32 | c;
}
#endif

int64_t clock_run_ms(void) {
  uint64_t c = clock_cycles();
  /* (c >> 8): 65536 a second; ms = that * 1000 / 65536 (no overflow for 400 years) */
  int64_t ms = (int64_t)(((c >> 8) * 1000u) >> 16);
  /* 6.1: corrected from the last change on, so a new correction does not move
   * the running time (before, it was applied to the whole time since start:
   * the stopwatch and a countdown jumped by up to a minute per day running) */
  int64_t d = ms - base_raw;
  return base_run + d + d * corr / 86400;
}

int64_t clock_abs_ms(void) { return clock_run_ms() + offset_ms; }

uint32_t clock_tod_ms(void) {
  int64_t t = clock_abs_ms() % (int64_t)DAY_MS;
  if (t < 0) t += DAY_MS;
  STATS->tod_ms = (uint32_t)t;
  return (uint32_t)t;
}

void clock_set(uint32_t tod_ms) {
  int64_t run = clock_run_ms();
  int64_t day = (clock_abs_ms()) / (int64_t)DAY_MS;   /* keep the day count (the alarm check compares minutes) */
  if (!clock_is_set) day = 1;
  offset_ms = day * (int64_t)DAY_MS + tod_ms - run;
  clock_is_set = 1;
  STATS->clock_sets++;
}

/* 6.5: the cart's clock read again while running (Real-time clock On): the
 * time follows it to the nearest day, so a read just after midnight does not
 * go back a day; snooze and the alarm check go on unchanged. */
void clock_follow(uint32_t tod_ms) {
  int64_t abs = clock_abs_ms();
  int64_t day = abs / (int64_t)DAY_MS;
  int64_t t = day * (int64_t)DAY_MS + tod_ms;
  if (t - abs > (int64_t)DAY_MS / 2) t -= DAY_MS;
  else if (abs - t > (int64_t)DAY_MS / 2) t += DAY_MS;
  offset_ms += t - abs;
  STATS->clock_follows++;
}

void clock_correction(int s_per_day) {
  if (s_per_day == corr) return;
  uint64_t c = clock_cycles();
  int64_t ms = (int64_t)(((c >> 8) * 1000u) >> 16);
  int64_t d = ms - base_raw;
  base_run += d + d * corr / 86400;               /* the running time now ... */
  base_raw = ms;
  corr = s_per_day;                               /* ... goes on from here: no jump of it nor of the time */
}
