/* halimj, 2026. GPL-3.0-or-later. gbmp3 internals (gbmp3.h). */
#pragma once
#include <stdint.h>
#include "gbmp3.h"
#if defined(__arm__) && !defined(GBMP3_PORT)
#define GBMP3_GBA 1        /* hot code, small tables and work buffers in the fast RAM (overlay ov_mp3) */
#define FASTTAB __attribute__((section(".iwram.rodata")))
#define WINTAB __attribute__((section(".iwram.rodata")))
#ifdef GBMP3_HUFF_COPY    /* the table stays in ROM; the app copies it to a RAM of its own (gbmp3.h) */
#define HUFFTAB
#else
#define HUFFTAB __attribute__((section(".ewram"))) __attribute__((aligned(4)))
#endif
#define FASTRAM __attribute__((section(".mp3_scratch"),aligned(4)))
#else
#define GBMP3_GBA 0
#define HUFFTAB
#if defined(__NDS__)       /* the DS's ARM9: hot code in the ITCM, small tables and the band samples in the DTCM */
#define FASTTAB __attribute__((section(".dtcm")))
#define WINTAB __attribute__((section(".dtcm"),aligned(4)))
#define FASTRAM __attribute__((aligned(32)))
#define HOTSUB __attribute__((section(".dtcm.bss"),aligned(4)))
#define GBMP3_W16 1
#else
#define FASTTAB
#define WINTAB __attribute__((aligned(4)))
#define FASTRAM __attribute__((aligned(8)))
#endif
#endif
#ifndef HOTSUB
#define HOTSUB FASTRAM
#endif
#ifndef GBMP3_W16          /* 32 x 16-bit products (ARMv5 SMULW): about 85 dB, half the time of 64-bit ones */
#define GBMP3_W16 0
#endif
#ifndef GBMP3_NARROW       /* 32-bit products with 12-bit factors: for the GBA's 8-bit sound and slow multiplier */
#define GBMP3_NARROW GBMP3_GBA
#endif
#if GBMP3_NARROW
#define FB 1               /* fraction bits of spectrum and subband samples (1.0: one step of 16-bit sound) */
#else
#define FB 10
#endif
#define MD_BYTES 4096u     /* bit reservoir and new frames, as big-endian halfwords */
#define SHORT 2
#define STOP 3
struct Gran {
  const uint8_t *sfb;
  uint16_t part23, big, comp;
  uint8_t gain, block, mixed, n_long, n_short, table[3], region[3], sub[3], preflag, scale, count1, scfsi;
};
#ifdef GBMP3_MONO_ONLY     /* a GBA app that only plays GBMP3_MONO: 2 KB less fast RAM */
#define HIST_N 512
#else
#define HIST_N 1024
#endif
extern int32_t gbmp3_xr[2][576], gbmp3_sub[576], gbmp3_hist[HIST_N];
#define MPEG1(h) ((h)[1] & 8)
#define JOINT_IS(h) (((h)[3] & 0xd0) == 0x50)
uint32_t gbmp3_feed(uint16_t *md, uint32_t at, const uint8_t *s, uint32_t n);
uint32_t gbmp3_scale(const uint16_t *md, uint32_t pos, const struct Gran *g, const uint8_t *h, int ch, uint8_t *keep, uint32_t *gain, int need, int ms);
int gbmp3_huffman(const uint16_t *md, uint32_t pos, uint32_t end, const struct Gran *g, const uint32_t *gain, int bands, int32_t *xr, int32_t *stop);
void gbmp3_words(void *d, const void *s, uint32_t bytes);   /* whole words, front to back */
void gbmp3_midside(int32_t *l, int32_t *r, int n);
void gbmp3_mix(int32_t *l, const int32_t *r, int n, int shift);
void gbmp3_antialias(int32_t *xr, int edges);
void gbmp3_long(const int32_t *x, int32_t *ovl, int32_t *out, int stride, int stop, int odd);
void gbmp3_short(const int32_t *x, int32_t *ovl, int32_t *out, int stride, int odd);
void gbmp3_tail(int32_t *ovl, int32_t *out, int stride, int stop, int odd);
void gbmp3_synth(int32_t *sub, int n, uint32_t slot, int32_t *hist, int16_t *pcm, int step);
