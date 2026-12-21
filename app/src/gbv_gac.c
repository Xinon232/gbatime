/* halimj, 2026. GPL-3.0-or-later.
 * GB3 sound decoder (audio format 3): gbamp3's GB3 v4 decoder (player/src/
 * gac4.c: the bit reader, the subblock residuals, the LPC synthesis, the
 * step-up of the reflection coefficients; gac4_arm.S: the order-8
 * synthesis), for one block per packet:
 *   u8 order, u8 initial step index, order x u8 reflection codes, (u8 0 to
 *   an even offset), order x s16 history (newest first), then the bitstream
 *   of ceil(n / 64) units of two 32-sample subblocks (LSB first, read in
 *   little-endian 16-bit words; past the end: zero bits).
 * Output: noise shaped to 9 bits and split for DirectSound A and B, as the
 * ADPCM decoder (gbv_audio.c). */
#include "gbv_gac.h"
#include "boost.h"
#include "gbv_gac_tables.h"

#if defined(GBV_HOST) || defined(GBT_PORT)
#define CODE
#define TABLE
#define FASTDATA
#else
#define CODE __attribute__((section(".iwram.gbvgac"), target("arm"), noinline))
#define TABLE __attribute__((section(".ewram.gbvgac"), aligned(4)))   /* (10 KiB: EWRAM, not ROM) */
#define FASTDATA __attribute__((section(".iwram.gbvgacdata"), aligned(4)))
void gbv_gac_synth8(int32_t *x, const int32_t *c, const int32_t *r);
void gbv_gac_synth4(int32_t *x, const int32_t *c, const int32_t *r);
void gbv_gac_shape9(const int32_t *x, unsigned n4, uint32_t *a, uint32_t *b, int32_t *err);
#endif

static const uint16_t lut[4][1024] TABLE = {GAC4_LUT0, GAC4_LUT1, GAC4_LUT2, GAC4_LUT3};
static const uint16_t header_lut[1024] TABLE = GAC4_HEADER_LUT;
static const int32_t steps[64] FASTDATA = GAC4_STEPS;
static const int16_t reflect[256] = GAC4_REFLECT;
#define DELTA 6
#define ZERO_SYMBOL 52
#define ESC_SYMBOL 53
#define PAIR_TABLES 2

static int clamp16(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

/* Reflection coefficient codes -> Q12 direct form (gbamp3's step_up; zeros past the order). */
static void step_up(const uint8_t *codes, unsigned n, int32_t *c) {
  int32_t a[8];
  for (unsigned m = 0; m < n; m++) {
    int k = reflect[codes[m]];
    for (unsigned i = 0; i < m; i++) c[i] = clamp16(a[i] - ((k * a[m - 1 - i] + 16384) >> 15));
    c[m] = (k + 4) >> 3;
    for (unsigned i = 0; i <= m; i++) a[i] = c[i];
  }
  for (unsigned i = n; i < 8; i++) c[i] = 0;
}

struct rd { uint32_t acc; unsigned cnt; const uint16_t *p, *end; unsigned idx; };
#define REFILL if (cnt < 16) { acc |= (uint32_t)(p < end ? *p++ : 0) << cnt; cnt += 16; }
#define CODE10(t, out) { REFILL unsigned e_ = (t)[acc & 1023], n_ = e_ >> 8; acc >>= n_; cnt -= n_; out = e_ & 255; }
#define RAW(nb, out) { REFILL out = acc & ((1u << (nb)) - 1); acc >>= (nb); cnt -= (nb); }
#define RAW12(out) { unsigned r_; RAW(12, r_); out = (int)r_ - (int)((r_ & 2048) << 1); }

/* One subblock's residuals times its step into q[32] (zeros for a zero subblock). */
static CODE void residuals(struct rd *r, int32_t *q) {
  uint32_t acc = r->acc;
  unsigned cnt = r->cnt;
  const uint16_t *p = r->p, *end = r->end;
  unsigned sym, tab;
  CODE10(header_lut, sym);
  if (sym == ZERO_SYMBOL) {
    for (unsigned i = 0; i < 32; i++) q[i] = 0;
  } else {
    if (sym >= ESC_SYMBOL) { unsigned v; tab = sym - ESC_SYMBOL; RAW(6, v); r->idx = v < 1 ? 1 : v; }
    else { tab = sym & 3; int v = (int)r->idx + (int)(sym >> 2) - DELTA; r->idx = v < 1 ? 1 : v > 63 ? 63 : (unsigned)v; }
    const uint16_t *t = lut[tab];
    int step = steps[r->idx];
    if (tab < PAIR_TABLES) {
      for (int32_t *e = q + 32; q < e; q += 2) {
        unsigned v;
        CODE10(t, v);
        if (v == 0x88) { int a, b; RAW12(a); RAW12(b); q[0] = a * step; q[1] = b * step; }
        else { q[0] = ((int)(v << 24) >> 28) * step; q[1] = ((int)(v << 28) >> 28) * step; }
      }
    } else {
      for (int32_t *e = q + 32; q < e; q++) {
        unsigned v;
        CODE10(t, v);
        int a;
        if (v == 0x80) RAW12(a) else a = (int8_t)v;
        *q = a * step;
      }
    }
  }
  r->acc = acc; r->cnt = cnt; r->p = p;
}

/* x[i] = clamp16(((2048 + sum c[k] x[i-1-k]) mod 2^32) >> 12 + q[i]) for 32 samples (x[-8..-1]: history). */
static CODE void synth(int32_t *x, const int32_t *c, const int32_t *q, unsigned order) {
#if defined(GBV_HOST) || defined(GBT_PORT)
  (void)order;
  for (int i = 0; i < 32; i++) {
    uint32_t a = 2048;
    for (int k = 0; k < 8; k++) a += (uint32_t)(c[k] * x[i - 1 - k]);
    x[i] = clamp16(((int32_t)a >> 12) + q[i]);
  }
#else
  if (order <= 4) gbv_gac_synth4(x, c, q);
  else gbv_gac_synth8(x, c, q);
#endif
}

/* The packet's samples into x16 (n of them, 64 at a time through cb). */
typedef void (*emit_fn)(const int32_t *x, unsigned n, void *ctx);
static CODE void decode(const uint8_t *src, unsigned bytes, unsigned n, emit_fn emit, void *ctx) {
  if (bytes < 2) {                               /* (no sound: silence) */
    static const int32_t z[64];
    for (unsigned i = 0; i < n; i += 64) emit(z, n - i < 64 ? n - i : 64, ctx);
    return;
  }
  unsigned order = src[0] > 8 ? 8 : src[0], pos = 2 + order;
  int32_t c[8], x[8 + 64], q[32];
  step_up(src + 2, order, c);
  pos += pos & 1;
  for (unsigned k = 0; k < 8; k++)
    x[7 - k] = k < order && pos + 2 * k + 1 < bytes ? (int16_t)(src[pos + 2 * k] | src[pos + 2 * k + 1] << 8) : 0;
  pos += 2 * order;
  struct rd r = {0, 0, (const uint16_t *)(src + (pos < bytes ? pos : bytes)), (const uint16_t *)(src + (bytes & ~1u)),
                 src[1] < 1 ? 1u : src[1] > 63 ? 63u : src[1]};
  for (unsigned done = 0; done < n; done += 64) {
    residuals(&r, q); synth(x + 8, c, q, order);
    residuals(&r, q); synth(x + 40, c, q, order);
    emit(x + 8, n - done < 64 ? n - done : 64, ctx);
    for (unsigned k = 0; k < 8; k++) x[k] = x[64 + k];
  }
}

struct out9 { gbv_smp *a, *b; int g, err; };
static CODE void emit9(const int32_t *x, unsigned n, void *ctx) {
  struct out9 *o = ctx;
  gbv_smp *a = o->a, *b = o->b;
  int g = o->g, err = o->err;
  /* 9 bits, noise shaped (gbv_audio.c SHAPE); four samples a word (the
   * halves go to EWRAM, where a byte store costs as much as a word) */
#ifdef GBT_PORT
#define SH9(v, ha, hb) { int y_ = clamp16(v); ha = y_ >> 1; hb = y_ - ha; }
#else
#define SH9(v, ha, hb) { int y_ = (v) + err; \
    if (y_ > 32511) y_ = 32511; else if (y_ < -32768) y_ = -32768; \
    int q_ = (y_ + 64) >> 7; err = y_ - (q_ << 7); ha = q_ >> 1; hb = q_ - ha; }
#endif
  unsigned i = 0;
#if !defined(GBV_HOST) && !defined(GBT_PORT)
  if (g == 256 && !(((uintptr_t)a | (uintptr_t)b) & 3)) {     /* (ARM: gbv_gac_arm.S) */
    int32_t e = err;
    gbv_gac_shape9(x, n >> 2, (uint32_t *)a, (uint32_t *)b, &e);
    err = e;
    i = n & ~3u;
  }
#endif
#ifndef GBT_PORT
  if (i == 0 && !(((uintptr_t)a | (uintptr_t)b) & 3)) {
    uint32_t *wa = (uint32_t *)a, *wb = (uint32_t *)b;
    for (; i + 4 <= n; i += 4) {
      int a0, b0, a1, b1, a2, b2, a3, b3;
      if (g == 256) { SH9(x[i], a0, b0) SH9(x[i + 1], a1, b1) SH9(x[i + 2], a2, b2) SH9(x[i + 3], a3, b3) }
      else {
        SH9(boost_apply(x[i], g), a0, b0) SH9(boost_apply(x[i + 1], g), a1, b1)
        SH9(boost_apply(x[i + 2], g), a2, b2) SH9(boost_apply(x[i + 3], g), a3, b3)
      }
      *wa++ = (uint32_t)(a0 & 255) | (uint32_t)(a1 & 255) << 8 | (uint32_t)(a2 & 255) << 16 | (uint32_t)a3 << 24;
      *wb++ = (uint32_t)(b0 & 255) | (uint32_t)(b1 & 255) << 8 | (uint32_t)(b2 & 255) << 16 | (uint32_t)b3 << 24;
    }
  }
#endif
  for (; i < n; i++) {
    int ha, hb;
    SH9(g == 256 ? x[i] : boost_apply(x[i], g), ha, hb)
    a[i] = (gbv_smp)ha; b[i] = (gbv_smp)hb;
  }
#undef SH9
  o->a += n; o->b += n; o->err = err;
}

void gbv_gac_decode(const uint8_t *src, unsigned bytes, unsigned n, gbv_smp *a, gbv_smp *b, int g, int32_t *err) {
  struct out9 o = {a, b, g, *err};
  decode(src, bytes, n, emit9, &o);
  *err = o.err;
}

struct out16 { int16_t *p; };
static void emit16(const int32_t *x, unsigned n, void *ctx) {
  struct out16 *o = ctx;
  for (unsigned i = 0; i < n; i++) o->p[i] = (int16_t)x[i];
  o->p += n;
}

void gbv_gac_decode16(const uint8_t *src, unsigned bytes, unsigned n, int16_t *out) {
  struct out16 o = {out};
  decode(src, bytes, n, emit16, &o);
}

/* ---- 5.0: GB3 song files (gbamp3's .gac): 1024-byte blocks, mono as their mid ----
 * A block (GAC_FORMAT.md in gbamp3): u16 frames, u8 mid order | side order
 * << 4, u8 bit 0 side silent, u8 mid / side initial step index, the mid then
 * side reflection codes (+ a zero byte to an even offset), the mid then side
 * history, then units of two mid subblocks and (stereo, side not silent)
 * one side subblock. The side is read past (L = M + S, R = M - S: the mid
 * is the mono sound). */
void gbv_gacblk_begin(struct gbv_gacblk *g, const uint8_t *b, unsigned channels, unsigned frames, unsigned skip) {
  unsigned om = b[2] & 15, os = b[2] >> 4;
  if (om > 8) om = 8;
  if (os > 8) os = 8;
  g->side = channels == 2 && !(b[3] & 1);
  if (!g->side) os = 0;
  unsigned refl = 6, pos = 6 + ((om + os + 1) & ~1u);
  step_up(b + refl, om, g->c);
  g->order = om;
  for (unsigned k = 0; k < 8; k++)
    g->x[7 - k] = k < om ? (int16_t)(b[pos + 2 * k] | b[pos + 2 * k + 1] << 8) : 0;
  /* 5.1: the side's predictor and history (after the mid's), for stereo output */
  step_up(b + refl + om, os, g->cs);
  g->order_s = os;
  for (unsigned k = 0; k < 8; k++)
    g->xs[7 - k] = k < os ? (int16_t)(b[pos + 2 * om + 2 * k] | b[pos + 2 * om + 2 * k + 1] << 8) : 0;
  g->prev = os ? g->xs[7] : 0;
  pos += 2 * (om + os);
  g->idx_m = b[4] < 1 ? 1u : b[4] > 63 ? 63u : b[4];
  g->idx_s = b[5] < 1 ? 1u : b[5] > 63 ? 63u : b[5];
  g->p = (const uint16_t *)(b + pos);
  g->end = (const uint16_t *)(b + 1024);
  g->acc = 0;
  g->cnt = 0;
  g->left = frames;
  g->skip = skip < frames ? skip : frames;
}

/* Up to `units` units (64 frames each) as 9-bit output; returns the samples
 * written to a / b (frames skipped after a seek are decoded, not written). */
CODE unsigned gbv_gacblk_units(struct gbv_gacblk *g, unsigned units, gbv_smp *a, gbv_smp *b, int gain, int32_t *err) {
  struct rd r = {g->acc, g->cnt, g->p, g->end, g->idx_m};
  int32_t q[32], *x = g->x;
  struct out9 o = {a, b, gain, *err};
  unsigned out = 0;
  for (unsigned u = 0; u < units && g->left; u++) {
    residuals(&r, q); synth(x + 8, g->c, q, g->order);
    residuals(&r, q); synth(x + 40, g->c, q, g->order);
    if (g->side) {                                /* (the side: read past) */
      unsigned im = r.idx;
      r.idx = g->idx_s;
      residuals(&r, q);
      g->idx_s = r.idx;
      r.idx = im;
    }
    unsigned n = g->left < 64 ? g->left : 64, i = 0;
    g->left -= n;
    if (g->skip) { i = g->skip < n ? g->skip : n; g->skip -= i; }
    if (n > i) { emit9(x + 8 + i, n - i, &o); out += n - i; }
    for (unsigned k = 0; k < 8; k++) x[k] = x[64 + k];
  }
  g->acc = r.acc; g->cnt = r.cnt; g->p = r.p; g->idx_m = r.idx;
  *err = o.err;
  return out;
}

#ifdef GBT_PORT
/* ---- 5.1: stereo output of a GB3 song (gbamp3's gac4_decode, stereo) ----
 * Side sample k of a unit is frame 2k + 1; even frames take the mean of it
 * and the one before (GAC_FORMAT.md, Stereo reconstruction). L = M + S,
 * R = M - S, each noise shaped to 8 bits as gbamp3:
 *   w = clamp(v + e, -32768, 32639), q = (w + 128) >> 8, e = w - 256 q. */
#ifdef GBT_PORT
#define SH8(v, e, out) { (void)e; out = (gbv_smp)clamp16(v); }
#else
#define SH8(v, e, out) { int w_ = (v) + e; if (w_ > 32639) w_ = 32639; else if (w_ < -32768) w_ = -32768; \
    int q_ = (w_ + 128) >> 8; e = w_ - (q_ << 8); out = (int8_t)q_; }
#endif
CODE unsigned gbv_gacblk_units_lr(struct gbv_gacblk *g, unsigned units, gbv_smp *l, gbv_smp *rr, int gain, int32_t *err) {
  struct rd r = {g->acc, g->cnt, g->p, g->end, g->idx_m};
  int32_t q[32], *x = g->x, *xs = g->xs;
  int el = err[0], er = err[1], prev = g->prev;
  unsigned out = 0;
  for (unsigned u = 0; u < units && g->left; u++) {
    residuals(&r, q); synth(x + 8, g->c, q, g->order);
    residuals(&r, q); synth(x + 40, g->c, q, g->order);
    if (g->side) {
      unsigned im = r.idx;
      r.idx = g->idx_s;
      residuals(&r, q);
      g->idx_s = r.idx;
      r.idx = im;
      synth(xs + 8, g->cs, q, g->order_s);
    } else {
      for (unsigned k = 8; k < 40; k++) xs[k] = 0;
    }
    unsigned n = g->left < 64 ? g->left : 64, i = 0;
    g->left -= n;
    if (g->skip) { i = g->skip < n ? g->skip : n; g->skip -= i; }
    const int32_t *m = x + 8, *sd = xs + 8;
#ifndef GBT_PORT
    if (gain == 256 && i == 0 && n == 64 && !(((uintptr_t)(l + out) | (uintptr_t)(rr + out)) & 3)) {
      /* the usual unit: whole, 0 dB, word aligned: four samples a word */
      uint32_t *wl = (uint32_t *)(l + out), *wr = (uint32_t *)(rr + out);
      for (unsigned k = 0; k < 32; k += 2) {
        int s1 = sd[k], s0 = (prev + s1) >> 1, s3 = sd[k + 1], s2 = (s1 + s3) >> 1;
        prev = s3;
        const int32_t *mm = m + 2 * k;
        int8_t a0, a1, a2, a3, b0, b1, b2, b3;
        SH8(mm[0] + s0, el, a0) SH8(mm[0] - s0, er, b0)
        SH8(mm[1] + s1, el, a1) SH8(mm[1] - s1, er, b1)
        SH8(mm[2] + s2, el, a2) SH8(mm[2] - s2, er, b2)
        SH8(mm[3] + s3, el, a3) SH8(mm[3] - s3, er, b3)
        *wl++ = (uint8_t)a0 | (uint32_t)(uint8_t)a1 << 8 | (uint32_t)(uint8_t)a2 << 16 | (uint32_t)(uint8_t)a3 << 24;
        *wr++ = (uint8_t)b0 | (uint32_t)(uint8_t)b1 << 8 | (uint32_t)(uint8_t)b2 << 16 | (uint32_t)(uint8_t)b3 << 24;
      }
      out += 64;
    } else
#endif
    for (unsigned f = 0; f < 64; f += 2) {
      int s1 = sd[f >> 1], s0 = (prev + s1) >> 1;
      prev = s1;
      for (unsigned h = 0; h < 2; h++) {
        unsigned ff = f + h;
        if (ff < i || ff >= n) continue;
        int sv = h ? s1 : s0, vl = m[ff] + sv, vr = m[ff] - sv;
        if (gain != 256) { vl = boost_apply(vl, gain); vr = boost_apply(vr, gain); }
        SH8(vl, el, l[out]);
        SH8(vr, er, rr[out]);
        out++;
      }
    }
    for (unsigned k = 0; k < 8; k++) { x[k] = x[64 + k]; xs[k] = xs[32 + k]; }
  }
  g->acc = r.acc; g->cnt = r.cnt; g->p = r.p; g->idx_m = r.idx; g->prev = prev;
  err[0] = el; err[1] = er;
  return out;
}

#undef SH8
#endif
