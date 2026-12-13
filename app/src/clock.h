/* halimj, 2026. GPL-3.0-or-later.
 * gbatime's clock. The GBA has no real-time clock, so the time is counted
 * by the CPU clock (16.78 MHz, 2^24 cycles a second): timers 2 + 3 run as
 * one 32-bit cycle counter (hw.h cycles()), and timer 3's overflow
 * interrupt (every 2^32 cycles, 256 s) counts its turns, so the counter is
 * 64 bits wide. The timers count in hardware whatever the CPU does (Halt
 * between refreshes, a card read with interrupts off), so no second is
 * lost while the app runs; the time is lost when the GBA is switched off
 * (or would be in the BIOS Stop sleep, which gbatime never uses).
 *
 * "Running time" (clock_run_ms) is the time since start, corrected by the
 * clock correction (seconds per day, the user's setting for a GBA whose
 * crystal runs fast or slow). The time of day is the running time plus an
 * offset the user sets (clock_set). */
#ifndef GBT_CLOCK_H
#define GBT_CLOCK_H
#include <stdint.h>

#define DAY_MS 86400000u
extern volatile uint32_t clock_epochs;   /* timer 3 overflows (the interrupt counts them) */

void clock_init(void);
/* Cycles since start (64 bits). */
uint64_t clock_cycles(void);
/* Running time in ms (corrected). */
int64_t clock_run_ms(void);
/* Time of day in ms (0 .. DAY_MS - 1). */
uint32_t clock_tod_ms(void);
/* The time of day from now on is tod_ms (the minutes already passed are not alarms). */
void clock_set(uint32_t tod_ms);
/* 1 once the time has been set. */
extern int clock_is_set;
/* Seconds per day (-60..60); the time of day does not jump when it changes. */
void clock_correction(int s_per_day);
/* 6.5: the cart clock read again: the time follows it (nearest day; no reset). */
void clock_follow(uint32_t tod_ms);
/* Absolute minute (running time + offset) / 60000, for the alarm check. */
int64_t clock_abs_ms(void);
#endif
