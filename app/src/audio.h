/* halimj, 2026. GPL-3.0-or-later. Sound output and the interrupt handler. */
#ifndef GBV_AUDIO_OUT_H
#define GBV_AUDIO_OUT_H
#include <stdint.h>
#include "smp.h"
#define AUDIO_RING 16384u   /* bytes = samples; 0.90 s at 18157 Hz, 0.50 s at 32768 Hz */
extern volatile uint32_t audio_wr, audio_rd, audio_debt, vblank_count;
extern uint32_t audio_wr_abs;   /* sound position (samples from the file's start) of audio_wr */
extern volatile uint32_t keys_now, keys_seen;   /* sampled by the interrupt (input.c reads them) */
unsigned keys_take_edges(void);                  /* test build GBV_KEY_LATCH only */
void irq_handler(void);
void audio_reset(uint32_t abs);
#ifdef GBT_PORT
/* The DS and 3DS: audio_start also takes a rate of its own; 1: a is the left
 * side and b the right (0: their sum on both). */
#define AUDIO_HZ(rate) (0x80000000u | (rate))
void audio_set_stereo(unsigned on);
#endif
void audio_start(unsigned timer_reload);
void audio_stop(void);
int audio_running(void);
unsigned audio_space(void);
unsigned audio_queued(void);
/* Adds n samples; abs_end is the sound position after them. */
/* 9-bit sound (2.0): every sample is two signed 8-bit halves, a for
 * DirectSound A and b for B (both at 100%: a + b is heard). */
void audio_push(const gbv_smp *a, const gbv_smp *b, unsigned n, uint32_t abs_end);
/* Sound position of the next sample the interrupt will hand to the FIFO. */
uint32_t audio_abs_rd(void);
/* While stopped: makes abs the next sample to play (drops what is before it,
 * or owes what is not there yet). */
void audio_align(uint32_t abs);
/* Forgets the ring from sound position abs on (it is written again);
 * 0 when that is too close to the read position. */
int audio_cut(uint32_t abs);
#endif
