/* halimj, 2026. GPL-3.0-or-later. gbmp3: the code that runs once per line,
 * band or sample (gbmp3.h). On the GBA it is ARM code in the fast RAM. The
 * Huffman loop and the 9-point DCT follow minimp3 (CC0), the rest is new. */
#include <string.h>
#define GBMP3_HOT 1
#include "gbmp3_int.h"
#include "gbmp3_tab.h"
int32_t gbmp3_xr[2][576] FASTRAM, gbmp3_sub[576] HOTSUB;
#if GBMP3_GBA
int32_t gbmp3_hist[HIST_N] FASTRAM;
#endif
#if GBMP3_GBA
#define SMALL __attribute__((optimize("Os"),noinline))
#define HOT
#elif defined(__NDS__)
#define HOT __attribute__((section(".itcm.gbmp3")))
#define SMALL HOT
#else
#define HOT
#define SMALL
#endif
#define ONCE HOT __attribute__((noinline,noclone))
#define INL static inline __attribute__((always_inline))
#if GBMP3_NARROW
#define K(x) ((int32_t)((x) * 4096.0 + ((x) < 0 ? -0.5 : 0.5)))
#define K2(x) K(x)
INL int32_t mulk(int32_t a, int32_t k) { return a * k >> 12; }
INL int32_t mulk2(int32_t a, int32_t k) { return a * k >> 12; }
INL int32_t mack(int32_t a, int32_t k, int32_t b, int32_t l) { return (a * k + b * l) >> 12; }
#elif GBMP3_W16
#define K(x) ((int32_t)((x) * 32767.0 + ((x) < 0 ? -0.5 : 0.5)))
#define K2(x) ((int32_t)((x) * 16384.0 + 0.5))
#if defined(__ARM_FEATURE_DSP)
INL int32_t smulw(int32_t a, int32_t k) { int32_t r; __asm__("smulwb %0,%1,%2" : "=r"(r) : "r"(a), "r"(k)); return r; }
INL int32_t smlaw(int32_t a, int32_t k, int32_t c) { int32_t r; __asm__("smlawb %0,%1,%2,%3" : "=r"(r) : "r"(a), "r"(k), "r"(c)); return r; }
#else
INL int32_t smulw(int32_t a, int32_t k) { return (int32_t)((int64_t)a * (int16_t)k >> 16); }
INL int32_t smlaw(int32_t a, int32_t k, int32_t c) { return c + smulw(a, k); }
#endif
INL int32_t mulk(int32_t a, int32_t k) { return smulw(a, k) * 2; }
INL int32_t mulk2(int32_t a, int32_t k) { return smulw(a, k) * 4; }
INL int32_t mack(int32_t a, int32_t k, int32_t b, int32_t l) { return smlaw(b, l, smulw(a, k)) * 2; }
#else
#define K(x) ((int32_t)((x) * 2147483647.0 + ((x) < 0 ? -0.5 : 0.5)))
#define K2(x) ((int32_t)((x) * 1073741824.0 + 0.5))   /* factors up to 2 */
INL int32_t mulk(int32_t a, int32_t k) { return (int32_t)(((int64_t)a * k + (1 << 30)) >> 31); }
INL int32_t mulk2(int32_t a, int32_t k) { return (int32_t)(((int64_t)a * k + (1 << 29)) >> 30); }
INL int32_t mack(int32_t a, int32_t k, int32_t b, int32_t l) { return (int32_t)(((int64_t)a * k + (int64_t)b * l + (1 << 30)) >> 31); }
#endif

/* n bytes to md[] (big-endian halfwords) at byte `at`; returns at + n. */
HOT uint32_t gbmp3_feed(uint16_t *md, uint32_t at, const uint8_t *s, uint32_t n) {
  uint32_t e = at + n;
  if ((at & 1) && n) { md[at >> 1] = (uint16_t)((md[at >> 1] & 0xff00) | *s++); at++; n--; }
  uint16_t *d = md + (at >> 1);
  while (n >= 2 && ((uintptr_t)d & 3)) { *d++ = (uint16_t)(s[0] << 8 | s[1]); s += 2; n -= 2; }
  uint32_t *w = (uint32_t *)(void *)d;
  unsigned o = (unsigned)(uintptr_t)s & 3;
  const uint32_t m = 0x00ff00ff;
  if (!o) {
    const uint32_t *q = (const uint32_t *)(const void *)s;
    for (; n >= 4; n -= 4) { uint32_t v = *q++; *w++ = (v & m) << 8 | ((v >> 8) & m); }
    s = (const uint8_t *)q;
  } else if (n >= 8) {
    const uint32_t *q = (const uint32_t *)(const void *)(s - o);
    unsigned lo = 8 * o, hi = 32 - lo;
    uint32_t a = *q++;
    for (; n >= 8; n -= 4, s += 4) { uint32_t b = *q++, v = a >> lo | b << hi; a = b; *w++ = (v & m) << 8 | ((v >> 8) & m); }
  }
  d = (uint16_t *)(void *)w;
  for (; n >= 2; n -= 2, s += 2) *d++ = (uint16_t)(s[0] << 8 | s[1]);
  if (n) *d = (uint16_t)(s[0] << 8);
  return e;
}

HOT void gbmp3_words(void *d, const void *s, uint32_t bytes) {
  uint32_t *a = d; const uint32_t *b = s;
  for (; bytes >= 16; bytes -= 16) { uint32_t p = b[0], q = b[1], r = b[2], t = b[3]; b += 4; a[0] = p; a[1] = q; a[2] = r; a[3] = t; a += 4; }
  for (; bytes; bytes -= 4) *a++ = *b++;
}
static const uint32_t gain_frac[4] FASTTAB = {0x80000000u, 0x9837f000u, 0xb504f300u, 0xd744fc00u};   /* 2^(i/4) Q31 */
INL uint32_t mdbits(const uint16_t *md, uint32_t pos, int n) {   /* up to 16 bits */
  const uint16_t *p = md + (pos >> 4);
  uint32_t v = (uint32_t)p[0] << 16 | p[1];
  return n ? v << (pos & 15) >> (32 - n) : 0;
}

/* Scale factors of a channel at md bit `pos` to gain[] (gbmp3_huffman), for
 * the first `need` bands; the new bit position. */
SMALL uint32_t gbmp3_scale(const uint16_t *md, uint32_t pos, const struct Gran *g, const uint8_t *h, int ch, uint8_t *keep, uint32_t *gain, int need, int ms) {
  const uint8_t *part = scf_part[!!g->n_short + !g->n_long];
  uint8_t size[4], scf[40]; int scfsi = g->scfsi, lsf = 0, at = 0;
  if (MPEG1(h)) {
    static const uint8_t dec[16] FASTTAB = {0, 1, 2, 3, 12, 5, 6, 7, 9, 10, 11, 13, 14, 15, 18, 19};
    int p = dec[g->comp];
    size[0] = size[1] = (uint8_t)(p >> 2); size[2] = size[3] = (uint8_t)(p & 3);
  } else {
    static const uint8_t mod[24] FASTTAB = {5, 5, 4, 4, 5, 5, 4, 1, 4, 3, 1, 1, 5, 6, 6, 1, 4, 4, 4, 1, 4, 3, 1, 1};
    int is = JOINT_IS(h) && ch, sfc = g->comp >> is, k = is * 12;
    for (;; k += 4) {
      int prod = mod[k] * mod[k + 1] * mod[k + 2] * mod[k + 3];
      if (sfc >= prod) { sfc -= prod; continue; }
      for (int i = 3; i >= 0; i--) { size[i] = (uint8_t)(sfc % mod[k + i]); sfc /= mod[k + i]; }
      break;
    }
    part += k + 4; scfsi = 0; lsf = 1;
  }
  for (int i = 0; i < 4 && part[i]; i++, scfsi <<= 1) {
    int n = part[i], b = size[i];
    if (scfsi & 8) for (int j = at; j < at + n; j++) scf[j] = keep[j];
    else if (!b) for (int j = at; j < at + n; j++) scf[j] = keep[j] = 0;
    else {
      int m = at >= need ? 0 : n, top = lsf ? (1 << b) - 1 : -1; uint32_t p = pos;
      for (int j = 0; j < m; j++, p += (uint32_t)b) { int s = (int)mdbits(md, p, b); keep[at + j] = (uint8_t)(s == top ? 255 : s); scf[at + j] = (uint8_t)s; }
      pos += (uint32_t)(n * b);
    }
    at += n;
  }
  while (at < 40) scf[at++] = 0;
  int sh = g->scale + 1;
  if (g->n_short) {
    for (int i = 0; i < g->n_short; i += 3) for (int j = 0; j < 3; j++) scf[g->n_long + i + j] = (uint8_t)(scf[g->n_long + i + j] + (g->sub[j] << (3 - sh)));
  } else if (g->preflag) {
    static const uint8_t pre[10] FASTTAB = {1, 1, 1, 1, 2, 2, 3, 3, 3, 2};
    for (int i = 0; i < 10; i++) scf[11 + i] = (uint8_t)(scf[11 + i] + pre[i]);
  }
  int base = g->gain - 210 - ms;
  for (int i = 0; i < need; i++) {
    int e = base - (scf[i] << sh), s = 10 - FB - (e >> 2);
    gain[i] = gain_frac[e & 3] | (uint32_t)(s < 0 ? 0 : s > 255 ? 255 : s);
  }
  return pos;
}

#ifdef GBMP3_HUFF_COPY
_Static_assert(sizeof huff_tabs == GBMP3_HUFF_BYTES, "GBMP3_HUFF_BYTES");
static const int16_t *huff_ram;
#define HUFF huff_ram
void gbmp3_huff_at(void *ram) { gbmp3_words(ram, huff_tabs, sizeof huff_tabs); huff_ram = ram; }
#else
#define HUFF huff_tabs
#endif
static HOT uint32_t __attribute__((noinline)) big_value(uint32_t x, uint32_t m, unsigned sh) {
  if (x > 8206) x = 8206;
#if GBMP3_NARROW
  uint64_t v = (uint64_t)pow_big[x] * m >> 4;    /* m Q15: Q25 */
#else
  uint64_t v = (uint64_t)pow_big[x] * m >> 20;   /* m Q31: Q25 */
#endif
  v = sh > 63 ? 0 : v >> sh;
  return v > 0x3fffffff ? 0x3fffffff : (uint32_t)v;
}
/* Bits of one channel of a granule, from bit `pos` to `end` of md, to lines
 * xr[0..stop), zero-filled. gain[]: per scale factor band, mantissa (high 24
 * bits) and right shift. Reads at most `bands` bands. Returns the number of
 * lines up to the last one that can be non-zero. */
HOT int gbmp3_huffman(const uint16_t *md, uint32_t pos, uint32_t end, const struct Gran *g, const uint32_t *gain, int bands, int32_t *xr, int32_t *stop) {
  int32_t *d = xr;
  const uint16_t *p = md + (pos >> 4);
  const uint8_t *sfb = g->sfb;
  uint32_t c = (uint32_t)p[0] << 16 | p[1];
  int n = 16 - (int)(pos & 15);            /* valid bits in c beyond the 16 always there */
  p += 2; c <<= pos & 15;
#if GBMP3_NARROW
#define SMALLV(x) (pow_small[x] * m)
#define ONEV (sh > 31 ? 0 : (int32_t)((m << 10) >> sh))
#define MANT(q) ((q) >> 16)
#else
#define SMALLV(x) ((uint32_t)((uint64_t)pow_small[x] * m >> 32))
#define ONEV (sh > 31 ? 0 : (int32_t)((m >> 6) >> sh))
#define MANT(q) ((q) & ~255u)
#endif
#define FILL() do { if (n < 0) { c |= (uint32_t)*p++ << -n; n += 16; } } while (0)
#define DROP(k) do { c <<= (k); n -= (k); } while (0)
#define AT() ((uint32_t)((p - md) << 4) - 16u - (uint32_t)n)
  int pairs = g->big, rem = 0;
  uint32_t m = 0; unsigned sh = 0;
  for (int r = 0; r < 3 && pairs; r++) {
    unsigned t = g->table[r], lin = huff_linbits[t];
    const int16_t *book = HUFF + huff_index[t];
    for (int k = g->region[r]; k >= 0 && pairs; k--) {
      if (!bands--) goto done;
      rem = *sfb++ >> 1;
      { uint32_t q = *gain++; m = MANT(q); sh = q & 255u; }
      int q = pairs < rem ? pairs : rem;
      pairs -= q; rem -= q;
      if (!huff_index[t]) { do { d[0] = d[1] = 0; d += 2; } while (--q); continue; }
      if (AT() > end) goto done;
      do {
        int leaf = book[c >> 27];
        if (leaf < 0) {
          DROP(5); FILL();
          do {
            int w = leaf & 7; leaf = book[(c >> (32 - w)) - (uint32_t)(leaf >> 3)];
            if (leaf < 0) { DROP(w); FILL(); }
          } while (leaf < 0);
        }
        DROP(leaf >> 8); FILL();
        for (int j = 2; j; j--, leaf >>= 4) {
          unsigned x = leaf & 15; uint32_t v = 0;
          if (x) {
            if (x == 15 && lin) {
              x += c >> (32 - lin); DROP((int)lin); FILL();
              v = x == 15 ? SMALLV(15) >> (sh > 31 ? 31 : sh) : big_value(x, m, sh);
            } else {
              v = SMALLV(x);
#if GBMP3_GBA
              __asm__("mov %0,%0,lsr %1" : "+r"(v) : "r"(sh));   /* 0 from 32 on */
#else
              v = sh > 31 ? 0 : v >> sh;
#endif
            }
            if ((int32_t)c < 0) v = -v;
            DROP(1);
          }
          *d++ = (int32_t)v;
        }
        FILL();
      } while (--q);
    }
  }
  {
    const uint8_t *quad = g->count1 ? quad_b : quad_a;
    int32_t one = ONEV;
    for (;;) {
      if (d + 4 > stop) break;
      unsigned leaf = quad[c >> 28];
      if (!(leaf & 8)) leaf = quad[(leaf >> 3) + (c << 4 >> (32 - (leaf & 3)))];
      DROP((int)(leaf & 7));
      if (AT() > end) break;
#define NEXTBAND() do { if (!rem) { if (!bands-- || !*sfb) goto done; rem = *sfb++ >> 1; uint32_t q = *gain++; m = MANT(q); sh = q & 255u; one = ONEV; } rem--; } while (0)
#define ONE(bit) do { int32_t v = 0; if (leaf & (bit)) { v = (int32_t)c < 0 ? -one : one; DROP(1); } *d++ = v; } while (0)
      NEXTBAND(); ONE(128); ONE(64);
      NEXTBAND(); ONE(32); ONE(16);
      FILL();
    }
  }
done:;
  int used = (int)(d - xr);
  while (d < stop) *d++ = 0;
  return used;
}

HOT void gbmp3_midside(int32_t *l, int32_t *r, int n) {
  do { int32_t a = *l, b = *r; *l++ = a + b; *r++ = a - b; } while (--n);
}
/* l = (l + r) >> shift */
HOT void gbmp3_mix(int32_t *l, const int32_t *r, int n, int shift) {
  do { int32_t a = *l + *r++; *l++ = a >> shift; } while (--n);
}

static const int32_t aa[16] FASTTAB = {
  K(0.857492926), K(0.514495755), K(0.881741997), K(0.471731969), K(0.949628649), K(0.313377454), K(0.983314592), K(0.181913200),
  K(0.995517816), K(0.094574193), K(0.999160558), K(0.040965583), K(0.999899195), K(0.014198569), K(0.999993155), K(0.003699975)};
HOT void gbmp3_antialias(int32_t *xr, int edges) {
  for (; edges > 0; edges--) {
    xr += 18;
    int32_t *u = xr, *d = xr - 1; const int32_t *k = aa;
    for (int i = 8; i; i--, k += 2) {
      int32_t a = *u, b = *d;
      *u++ = mack(a, k[0], b, -k[1]);
      *d-- = mack(a, k[1], b, k[0]);
    }
  }
}

INL void dct9(int32_t *y) {
  int32_t s0 = y[0], s2 = y[2], s4 = y[4], s6 = y[6], s8 = y[8], t0, t2, t4;
  t0 = s0 + (s6 >> 1); s0 -= s6;
  t4 = mulk(s4 + s2, K(0.93969262)); t2 = mulk(s8 + s2, K(0.76604444)); s6 = mulk(s4 - s8, K(0.17364818));
  s4 += s8 - s2; s2 = s0 - (s4 >> 1);
  y[4] = s4 + s0; s8 = t0 - t2 + s6; s0 = t0 - t4 + t2; s4 = t0 + t4 - s6;
  int32_t s1 = y[1], s3 = y[3], s5 = y[5], s7 = y[7];
  s3 = mulk(s3, K(0.86602540));
  t0 = mulk(s5 + s1, K(0.98480775)); t4 = mulk(s5 - s7, K(0.34202014)); t2 = mulk(s1 + s7, K(0.64278761));
  s1 = mulk(s1 - s5 - s7, K(0.86602540));
  s5 = t0 - s3 - t2; s7 = t4 - s3 - t0; s3 = t4 + s3 - t2;
  y[0] = s4 - s7; y[1] = s2 + s1; y[2] = s0 - s3; y[3] = s8 + s5;
  y[5] = s8 - s5; y[6] = s0 + s3; y[7] = s2 - s1; y[8] = s4 + s7;
}
/* per i: twiddles t[i], t[9 + i]; window w[i], w[9 + i], and those of a stop block */
#define TW(a, b, c, d, e, f) {K(a), K(b), K(c), K(d), K(e), K(f)}
static const int32_t tw36[9][6] FASTTAB = {
  TW(0.73727734, 0.67559021, 0.99904822, 0.04361939, 1.0, 0.0), TW(0.79335334, 0.60876143, 0.99144486, 0.13052619, 1.0, 0.0),
  TW(0.84339145, 0.53729961, 0.97629601, 0.21643961, 1.0, 0.0), TW(0.88701083, 0.46174861, 0.95371695, 0.30070580, 1.0, 0.0),
  TW(0.92387953, 0.38268343, 0.92387953, 0.38268343, 1.0, 0.0), TW(0.95371695, 0.30070580, 0.88701083, 0.46174861, 1.0, 0.0),
  TW(0.97629601, 0.21643961, 0.84339145, 0.53729961, 0.99144486, 0.13052619), TW(0.99144486, 0.13052619, 0.79335334, 0.60876143, 0.92387953, 0.38268343),
  TW(0.99904822, 0.04361939, 0.73727734, 0.67559021, 0.79335334, 0.60876143)};
/* 18 lines and the 9 kept values to 18 samples, out[0], out[stride].. An odd
 * band's odd samples change sign (the filterbank's frequency inversion). */
HOT void gbmp3_long(const int32_t *x, int32_t *ovl, int32_t *out, int stride, int stop, int odd) {
  int32_t co[9], si[9];
  co[0] = -x[0]; si[0] = x[17];
  for (int i = 0; i < 4; i++, x += 4) {
    int32_t a = x[1], b = x[2], c = x[3], d = x[4];
    si[8 - 2 * i] = a - b; co[1 + 2 * i] = a + b;
    si[7 - 2 * i] = d - c; co[2 + 2 * i] = -(c + d);
  }
  dct9(co); dct9(si);
  int32_t *end = out + 17 * stride;
  const int32_t *t = tw36[0], *w = t + 2 + 2 * stop;
  for (int i = 0; i < 9; i++, t += 6, w += 6) {
    int32_t c = co[i], s = (i & 1) ? -si[i] : si[i], o = *ovl, a, b;
    int32_t sum = mack(c, t[1], s, t[0]);
    *ovl++ = mack(c, t[0], s, -t[1]);
    a = mack(o, w[0], sum, -w[1]); b = mack(o, w[1], sum, w[0]);
    if (odd) { if (i & 1) a = -a; else b = -b; }
    *out = a; out += stride; *end = b; end -= stride;
  }
}
/* A band without lines: only the kept values sound. */
SMALL void gbmp3_tail(int32_t *ovl, int32_t *out, int stride, int stop, int odd) {
  int32_t *end = out + 17 * stride;
  const int32_t *w = tw36[0] + 2 + 2 * stop;
  for (int i = 0; i < 9; i++, w += 6) {
    int32_t o = *ovl, a = 0, b = 0;
    if (o) { *ovl = 0; a = mulk(o, w[0]); b = mulk(o, w[1]); if (odd) { if (i & 1) a = -a; else b = -b; } }
    ovl++; *out = a; out += stride; *end = b; end -= stride;
  }
}
static const int32_t tw12[3][4] FASTTAB = {   /* twiddles t[i], t[3 + i], t[2 - i], t[5 - i] */
  {K(0.79335334), K(0.60876143), K(0.99144486), K(0.13052619)},
  {K(0.92387953), K(0.38268343), K(0.92387953), K(0.38268343)},
  {K(0.99144486), K(0.13052619), K(0.79335334), K(0.60876143)}};
INL void idct3(int32_t x0, int32_t x1, int32_t x2, int32_t *d) {
  int32_t m = mulk(x1, K(0.86602540)), a = x0 - (x2 >> 1);
  d[1] = x0 + x2; d[0] = a + m; d[2] = a - m;
}
static SMALL void imdct12(const int32_t *x, int32_t *dst, int32_t *ovl) {
  int32_t co[3], si[3];
  idct3(-x[0], x[6] + x[3], x[12] + x[9], co);
  idct3(x[15], x[12] - x[9], x[6] - x[3], si);
  si[1] = -si[1];
  for (int i = 0; i < 3; i++) {
    const int32_t *t = tw12[i];
    int32_t o = ovl[i], sum = mack(co[i], t[1], si[i], t[0]);
    ovl[i] = mack(co[i], t[0], si[i], -t[1]);
    dst[i] = mack(o, t[2], sum, -t[3]);
    dst[5 - i] = mack(o, t[3], sum, t[2]);
  }
}
SMALL void gbmp3_short(const int32_t *x, int32_t *ovl, int32_t *out, int stride, int odd) {
  int32_t o[18];
  for (int i = 0; i < 6; i++) o[i] = ovl[i];
  imdct12(x, o + 6, ovl + 6); imdct12(x + 1, o + 12, ovl + 6); imdct12(x + 2, ovl, ovl + 6);
  for (int i = 0; i < 18; i += 2, out += 2 * stride) { out[0] = o[i]; out[stride] = odd ? -o[i + 1] : o[i + 1]; }
}

/* DCT-II of 4 .. 32 values: C[m] = sum x[k] cos(m (2k + 1) pi / 2N) */
#define DCT4(x0, x1, x2, x3, y0, y1, y2, y3) do { \
  int32_t s_ = (x0) + (x3), t_ = (x1) + (x2), d_ = (x0) - (x3), e_ = (x1) - (x2); \
  y0 = s_ + t_; y2 = mulk(s_ - t_, K(0.70710678)); \
  y1 = mack(d_, K(0.92387953), e_, K(0.38268343)); y3 = mack(d_, K(0.38268343), e_, K(-0.92387953)); } while (0)
INL void dct8(const int32_t *x, int32_t *y, int st) {
  int32_t a0 = x[0], a7 = x[7], a1 = x[1], a6 = x[6], a2 = x[2], a5 = x[5], a3 = x[3], a4 = x[4], z0, z1, z2, z3;
  DCT4(a0 + a7, a1 + a6, a2 + a5, a3 + a4, y[0], y[2 * st], y[4 * st], y[6 * st]);
  a0 = mulk2(a0 - a7, K2(1.96157056)); a1 = mulk2(a1 - a6, K2(1.66293922));
  a2 = mulk2(a2 - a5, K2(1.11114047)); a3 = mulk2(a3 - a4, K2(0.39018064));
  DCT4(a0, a1, a2, a3, z0, z1, z2, z3);
  z0 >>= 1; y[st] = z0; z1 -= z0; y[3 * st] = z1; z2 -= z1; y[5 * st] = z2; y[7 * st] = z3 - z2;
}
static const int32_t cos16[8] FASTTAB = {K2(1.99036945), K2(1.91388067), K2(1.76384253), K2(1.54602091), K2(1.26878657), K2(0.94279347), K2(0.58056935), K2(0.19603428)};
#ifdef GBMP3_MONO_ONLY   /* only for songs up to 24 kHz here: from ROM */
#define SLOWTAB
#define SLOW __attribute__((section(".romcode"),noinline,noclone))
#else
#define SLOWTAB FASTTAB
#define SLOW ONCE
#endif
static const int32_t cos32[16] SLOWTAB = {
  K2(1.99759091), K2(1.97835302), K2(1.94006251), K2(1.88308813), K2(1.80797859), K2(1.71545724), K2(1.60641506), K2(1.48190225),
  K2(1.34311789), K2(1.19139846), K2(1.02820549), K2(0.85511019), K2(0.67377971), K2(0.48596036), K2(0.29346095), K2(0.09813535)};
static ONCE void dct8n(const int32_t *x, int32_t *y, int st) { dct8(x, y, st); }
static ONCE void dct16(const int32_t *x, int32_t *y, int st) {
  int32_t z[16];
  for (int k = 0; k < 8; k++) { int32_t a = x[k], b = x[15 - k]; z[k] = a + b; z[8 + k] = mulk2(a - b, cos16[k]); }
  dct8n(z, y, 2 * st); dct8n(z + 8, y + st, 2 * st);
  int32_t v = y[st] >> 1; y[st] = v;
  for (int k = 3; k < 16; k += 2) { v = y[k * st] - v; y[k * st] = v; }
}
static SLOW void dct32(const int32_t *x, int32_t *y) {
  int32_t z[32];
  for (int k = 0; k < 16; k++) { int32_t a = x[k], b = x[31 - k]; z[k] = a + b; z[16 + k] = mulk2(a - b, cos32[k]); }
  dct16(z, y, 2); dct16(z + 16, y + 1, 2);
  int32_t v = y[1] >> 1; y[1] = v;
  for (int k = 3; k < 32; k += 2) { v = y[k] - v; y[k] = v; }
}

#if GBMP3_GBA || (GBMP3_W16 && defined(__ARM_FEATURE_DSP))
#define ROWS_ASM 1
void gbmp3_rows(const int32_t *e, const int32_t *o, const win_t *w, int16_t *mid, int rows, int wskip, int step);   /* gbmp3_arm.S */
#else
INL int clip16(int32_t v) { if ((v >> 15) != (v >> 31)) v = 0x7fff ^ (v >> 31); return v; }
#endif
#if GBMP3_NARROW
typedef int32_t sum_t;
#define SUMQ (FB + 13)
#define PROD(a, b) ((a) * (b))
#elif GBMP3_W16
typedef int32_t sum_t;
#define SUMQ (FB - 2)
#define PROD(a, b) smulw(a, b)
#else
typedef int64_t sum_t;
#define SUMQ (FB + 16)
#define PROD(a, b) ((sum_t)(a) * (b))
#endif
/* 18 time slots of n (8, 16, 32) subband samples to 18 n sound samples. The
 * MPEG window is taken at every (32 / n)th point: the same filterbank with
 * the bands above n left out and only the samples kept that carry the rest.
 * hist: 32 n values, for each DCT output the last 16 slots, even and odd
 * slots apart, each half stored twice so that 8 in order are always there. */
HOT void gbmp3_synth(int32_t *sub, int n, uint32_t slot, int32_t *hist, int16_t *pcm, int step) {
  const int M = 32 / n;
  int32_t c[32];
  for (int s = 0; s < 18; s++, sub += n, slot++) {
    if (n == 8) dct8n(sub, c, 1); else if (n == 16) dct16(sub, c, 1); else dct32(sub, c);
    unsigned q = (slot >> 1) & 7, qo = ((slot - 1) >> 1) & 7;
    int32_t *even = hist + ((slot & 1) ? 16 * n : 0), *oddh = hist + ((slot & 1) ? 0 : 16 * n);
    { int32_t *h = even + q; for (int k = 0; k < n; k++, h += 16) { int32_t v = c[k]; h[0] = v; h[8] = v; } }
    const win_t *w = synth_win;
    const int32_t *e = even + 16 * n + q + 1, *o = oddh + qo + 1;
#if ROWS_ASM
    gbmp3_rows(e, o, w, pcm + step * (n / 2), n / 2, (M - 1) * 32 * (int)sizeof(win_t), step * 2);
#else
    int16_t *lo = pcm + step * (n / 2), *hi = lo;
    for (int r = 0; r <= n / 2; r++, e -= 16, o += 16, w += 32 * M, lo -= step, hi += step) {
      sum_t a, b;
      {
        a = b = (sum_t)1 << (SUMQ - 1);
        for (int t = 0; t < 8; t++) {
          const win_t *wt = w + (t & 3) + (t & 4) * 2;
          if (r) { a += PROD(e[t], wt[0]); b += PROD(e[t], wt[4]); }
          a += PROD(o[t], wt[16]); b += PROD(o[t], wt[20]);
        }
      }
      if (2 * r < n) *hi = (int16_t)clip16((int32_t)(b >> SUMQ));
      *lo = (int16_t)clip16((int32_t)(a >> SUMQ));
    }
#endif
    pcm += step * n;
  }
}
