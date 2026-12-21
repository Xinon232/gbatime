/* halimj, 2026. GPL-3.0-or-later. gbmp3: frames, side info, scale factors and
 * the order of the steps (gbmp3.h). Side info, scale factor and intensity
 * stereo reading follow minimp3 (CC0). */
#include <string.h>
#include "gbmp3_int.h"
#include "gbmp3_tab.h"
#ifdef GBMP3_PROFILE   /* test builds: cycles per stage from the cascaded timers 2 and 3 */
unsigned mp3_prof[8];
static unsigned prof_now(void) { unsigned h, l, k; do { h = *(volatile unsigned short *)0x400010c; l = *(volatile unsigned short *)0x4000108; k = *(volatile unsigned short *)0x400010c; } while (h != k); return h << 16 | l; }
#define PROF(stage, code) do { unsigned t_ = prof_now(); code; mp3_prof[stage] += prof_now() - t_; } while (0)
#else
#define PROF(stage, code) do { code; } while (0)
#endif
struct Bits { const uint8_t *p; uint32_t pos; };
static struct State {
  uint16_t *md; int32_t *ovl, *hist;
  uint32_t fill, slot;              /* bytes in md; synthesis time slot */
  int mode, n, bands, lines, apart, last_n;
  int live[2];                      /* bands whose overlap may be non-zero */
  struct Gran gran[4]; uint32_t gain[41];
  uint8_t scf[2][40];               /* scale factors (or intensity positions) of the last granule */
} S;
#define MONO(h) (((h)[3] & 0xc0) == 0xc0)
#define JOINT_MS(h) (((h)[3] & 0xe0) == 0x60)

static uint32_t bits(struct Bits *b, int n) {
  uint32_t v = 0; const uint8_t *p = b->p + (b->pos >> 3); int have = 8 - (int)(b->pos & 7);
  if (!n) return 0;
  b->pos += (uint32_t)n; v = *p++ & (255u >> (8 - have));
  while (have < n) { v = v << 8 | *p++; have += 8; }
  return v >> (have - n);
}
void gbmp3_init(void *arena, int mode) {
  uint8_t *a = arena;
  memset(a, 0, GBMP3_ARENA);
  memset(&S, 0, sizeof S);
  S.mode = mode;
  S.ovl = (int32_t *)(void *)a; a += 2 * 32 * 9 * 4;
  S.hist = (int32_t *)(void *)a; a += 2 * 32 * 32 * 4;
  S.md = (uint16_t *)(void *)a;
}

int gbmp3_sync(const uint8_t *p, int n) {
  for (int i = 0; i + 1 < n; i++) if (p[i] == 0xff && (p[i + 1] & 0xe0) == 0xe0) return i;
  return -1;
}

static int rate_index(const uint8_t *h) {   /* 0-8: 11025.. (MPEG-2.5), 22050.., 44100.. */
  return ((h[2] >> 2) & 3) + (((h[1] >> 3) & 1) + ((h[1] >> 4) & 1)) * 3;
}

static int side_info(struct Bits *b, struct Gran *g, const uint8_t *h, uint32_t *begin) {
  int sr = rate_index(h), count = MONO(h) ? 1 : 2;
  uint32_t scfsi = 0;
  sr -= sr != 0;
  if (MPEG1(h)) { count *= 2; *begin = bits(b, 9); scfsi = bits(b, 7 + count); }
  else *begin = bits(b, 8 + count) >> count;
  do {
    uint32_t t;
    if (MONO(h)) scfsi <<= 4;
    g->part23 = (uint16_t)bits(b, 12); g->big = (uint16_t)bits(b, 9);
    if (g->big > 288) return -1;
    g->gain = (uint8_t)bits(b, 8); g->comp = (uint16_t)bits(b, MPEG1(h) ? 4 : 9);
    g->sfb = sfb_long[sr]; g->n_long = 22; g->n_short = 0;
    if (bits(b, 1)) {
      g->block = (uint8_t)bits(b, 2);
      if (!g->block) return -1;
      g->mixed = (uint8_t)bits(b, 1); g->region[0] = 7; g->region[1] = 255;
      if (g->block == SHORT) {
        scfsi &= 0x0f0f;
        if (!g->mixed) { g->region[0] = 8; g->sfb = sfb_short[sr]; g->n_long = 0; g->n_short = 39; }
        else { g->sfb = sfb_mixed[sr]; g->n_long = MPEG1(h) ? 8 : 6; g->n_short = 30; }
      }
      t = bits(b, 10) << 5;
      for (int i = 0; i < 3; i++) g->sub[i] = (uint8_t)bits(b, 3);
    } else {
      g->block = g->mixed = 0; t = bits(b, 15);
      g->region[0] = (uint8_t)bits(b, 4); g->region[1] = (uint8_t)bits(b, 3);
    }
    g->region[2] = 255;
    g->table[0] = (uint8_t)(t >> 10); g->table[1] = (uint8_t)((t >> 5) & 31); g->table[2] = (uint8_t)(t & 31);
    g->preflag = MPEG1(h) ? (uint8_t)bits(b, 1) : g->comp >= 500;
    g->scale = (uint8_t)bits(b, 1); g->count1 = (uint8_t)bits(b, 1);
    g->scfsi = (uint8_t)((scfsi >> 12) & 15); scfsi <<= 4; g++;
  } while (--count);
  return 0;
}

static int32_t mulq(int32_t a, int32_t k) { return (int32_t)(((int64_t)a * k) >> 30); }
/* Intensity stereo: bands above the right channel's last line hold the left
 * channel's sound and a position. */
static void intensity(int32_t *l, uint8_t *pos, const struct Gran *g, const uint8_t *h, int step2) {
  static const int32_t pan[14] = {0, 1073741824, 226908345, 846833479, 393016785, 680725039, 536870912, 536870912, 680725039, 393016785, 846833479, 226908345, 1073741824, 0};
  static const uint32_t frac[4] = {536870912u, 638450708u, 759250125u, 902905651u};   /* 2^(i/4) Q29 */
  int32_t *r = gbmp3_xr[1]; int top[3] = {-1, -1, -1}, n = g->n_long + g->n_short, blocks = g->n_short ? 3 : 1, at = 0;
  for (int i = 0; i < n; at += g->sfb[i], i++) for (int k = 0; k < g->sfb[i]; k++) if (r[at + k]) { top[i % 3] = i; break; }
  if (g->n_long) { int t = top[0] > top[1] ? top[0] : top[1]; if (top[2] > t) t = top[2]; top[0] = top[1] = top[2] = t; }
  for (int i = 0; i < blocks; i++) {
    int it = n - blocks + i, prev = it - blocks;
    pos[it] = top[i] >= prev ? (MPEG1(h) ? 3 : 0) : pos[prev];
  }
  for (int i = 0; g->sfb[i]; i++) {
    unsigned p = pos[i], c = g->sfb[i];
    if (i > top[i % 3] && p < (MPEG1(h) ? 7u : 64u)) {
      int32_t kl, kr;
      if (MPEG1(h)) { kl = pan[2 * p]; kr = pan[2 * p + 1]; }
      else {
        int e = (int)((p + 1) >> 1) << step2;   /* quarter steps down */
        kl = 1073741824; kr = e > 120 ? 0 : (int32_t)((e & 3 ? frac[4 - (e & 3)] : 1073741824u) >> (e >> 2));
        if (p & 1) { int32_t t = kl; kl = kr; kr = t; }
      }
      if (JOINT_MS(h)) { kl = mulq(kl, 1518500250); kr = mulq(kr, 1518500250); }
      for (unsigned k = 0; k < c; k++) { r[k] = mulq(l[k], kr); l[k] = mulq(l[k], kl); }
    } else if (JOINT_MS(h)) gbmp3_midside(l, r, (int)c);
    l += c; r += c;
  }
}

/* Short blocks: the lines of the three windows side by side. */
static void reorder(int32_t *x, const uint8_t *sfb, const int32_t *stop) {
  int32_t *t = gbmp3_sub;
  for (; sfb[0] && x < stop; sfb += 3) {
    int len = sfb[0]; const int32_t *s = x; int32_t *d = t;
    for (int i = 0; i < len; i++, s++) { *d++ = s[0]; *d++ = s[len]; *d++ = s[2 * len]; }
    gbmp3_words(x, t, (uint32_t)(3 * len) * 4); x += 3 * len;
  }
}

/* Lines of a channel to subband samples, out[time * n + band]. */
static void hybrid(int32_t *x, const struct Gran *g, int ch, int used, int32_t *out, int rate8k) {
  int n = S.n, plain = g->mixed ? 2 << rate8k : 0, longs = g->n_short ? plain : 32, top, b;   /* mixed: the lowest bands keep the normal window */
  int32_t *ovl = S.ovl + 288 * ch;
  if (g->n_short) {
    reorder(x + 18 * longs, g->sfb + g->n_long, x + S.lines);
    top = S.bands;
  } else {
    top = (used + 7) / 18 + 1;           /* aliasing reaches from the last 8 lines of a band into the next */
    if (top > S.bands) top = S.bands;
  }
  int edges = g->n_short ? longs - 1 : top; if (edges > 31) edges = 31;
  if (edges > S.bands) edges = S.bands;
  gbmp3_antialias(x, edges);
  int live = S.live[ch] > top ? S.live[ch] : top, stop = g->block == STOP;
  for (b = 0; b < top; b++, x += 18, ovl += 9)
    if (b < longs) gbmp3_long(x, ovl, out + b, n, stop && b >= plain, b & 1);
    else gbmp3_short(x, ovl, out + b, n, b & 1);
  for (; b < live; b++, ovl += 9) gbmp3_tail(ovl, out + b, n, stop && b >= plain, b & 1);
  for (; b < n; b++) { int32_t *o = out + b; for (int i = 0; i < 18; i++, o += n) *o = 0; }
  S.live[ch] = top;
}

#if GBMP3_GBA
#define HIST_CLEAR memset(gbmp3_hist, 0, sizeof gbmp3_hist)
#define HIST_FAST(c) ((c) ? gbmp3_hist : S.hist)
#else
#define HIST_CLEAR (void)0
#define HIST_FAST(c) S.hist
#endif
int gbmp3_decode(const uint8_t *f, int bytes, int16_t *pcm, struct GbMp3Info *info) {
  static const uint16_t rates[9] = {11025, 12000, 8000, 22050, 24000, 16000, 44100, 48000, 32000};
  struct Gran *gran = S.gran, *g = gran; struct Bits b; uint32_t begin, *gain = S.gain;
  if (bytes < 24 || f[0] != 0xff || (f[1] & 0xe6) != 0xe2 || (f[1] & 0x18) == 8 || (f[2] & 0x0c) == 0x0c) return GBMP3_BAD_HEADER;
  int hz = rates[rate_index(f)], ch = MONO(f) ? 1 : 2, grans = MPEG1(f) ? 2 : 1, side = MPEG1(f) ? (ch == 1 ? 17 : 32) : (ch == 1 ? 9 : 17);
  int head = f[1] & 1 ? 4 : 6, mix = S.mode == GBMP3_MONO, outch = mix ? 1 : ch;
  if (S.mode == GBMP3_FULL) { S.n = 32; S.bands = 32; }
  else if (hz >= 32000) { S.bands = mix || ch == 1 ? (hz > 44100 ? 12 : 14) : GBMP3_STEREO_BANDS; S.n = S.bands > 8 ? 16 : 8; }
  else if (hz >= 16000 && !(mix || ch == 1)) { S.n = 16; S.bands = 16; }
  else { S.n = 32; S.bands = 32; }
  if (S.n != S.last_n) { S.last_n = S.n; memset(S.hist, 0, 8192); HIST_CLEAR; }
  info->channels = outch; info->rate = hz; info->rate_div = 32 / S.n; info->samples = grans * 18 * S.n * outch;
  b.p = f + head; b.pos = 0;
  int bad = bytes < head + side;
  if (!bad) PROF(0, bad = side_info(&b, gran, f, &begin));
  if (bad) { S.fill = 0; return GBMP3_BAD_SIDE; }
  int32_t *hist = HIST_FAST(S.mode != GBMP3_FULL && 32 * S.n * outch <= HIST_N);

  /* the frame's data behind the reservoir */
  uint32_t n = (uint32_t)(bytes - head - side), have = S.fill;
  int ok = begin <= have;
  uint32_t pos = (have - begin) * 8, limit;
  PROF(1, S.fill = gbmp3_feed(S.md, have, f + head + side, n));
  limit = S.fill * 8;
  { uint32_t sum = 0; for (int i = 0; i < grans * ch; i++) sum += gran[i].part23; if (ok && pos + sum > limit) ok = 0; }
  int need_all = JOINT_IS(f) != 0;
  if (ok) for (int gr = 0; gr < grans; gr++, g += ch) {
    int used[2] = {0, 0}, lines[2], ms = JOINT_MS(f), rate8k = rate_index(f) == 2, only_mid;
    only_mid = mix && ch == 2 && ms && !need_all && g[0].block == g[1].block && g[0].mixed == g[1].mixed;
    for (int c = 0; c < ch; c++, pos += g[c - 1].part23) {
      const uint8_t *sfb = g[c].sfb; int total = g[c].n_long + g[c].n_short, need = 0, at = 0, want = S.bands < 32 ? S.bands * 18 + 8 : 576;
      while (need < total && sfb[need] && at < want) at += sfb[need++];
      if (g[c].n_short) while (need > g[c].n_long && (need - g[c].n_long) % 3) at += sfb[need++];
      if (need_all) need = total;
      if (need == total) at = 576;
      lines[c] = at; S.lines = at;
      uint32_t p;
      PROF(2, p = gbmp3_scale(S.md, pos, &g[c], f, c, S.scf[c], gain, need, ms ? 2 : 0));
      if (c && only_mid) continue;   /* (L + R) / 2 is the mid channel */
      gain[need] = 0;
      PROF(3, used[c] = gbmp3_huffman(S.md, p, pos + g[c].part23, &g[c], gain, need_all ? 40 : need, gbmp3_xr[c], gbmp3_xr[c] + at));
    }
    int most = used[0] > used[1] ? used[0] : used[1];
    if (ch == 2 && need_all) { intensity(gbmp3_xr[0], S.scf[1], g, f, g[1].comp & 1); used[0] = used[1] = 576; }
    else if (ch == 2 && ms && !only_mid) { if (most) PROF(4, gbmp3_midside(gbmp3_xr[0], gbmp3_xr[1], most)); used[0] = used[1] = most; }
    if (mix && ch == 2) {
      int same = g[0].block == g[1].block && g[0].mixed == g[1].mixed;
      if (same) {
        if (S.apart) { gbmp3_mix(S.ovl, S.ovl + 288, 288, 0); memset(S.ovl + 288, 0, 288 * 4); if (S.live[1] > S.live[0]) S.live[0] = S.live[1]; S.live[1] = 0; S.apart = 0; }
        if (!only_mid) { if (most) PROF(4, gbmp3_mix(gbmp3_xr[0], gbmp3_xr[1], most, 1)); used[0] = most; }
        S.lines = lines[0];
        PROF(5, hybrid(gbmp3_xr[0], &g[0], 0, used[0], gbmp3_sub, rate8k));
      } else {
        S.apart = 1;
        for (int i = 0; i < 576; i++) { gbmp3_xr[0][i] >>= 1; gbmp3_xr[1][i] >>= 1; }
        S.lines = lines[1]; hybrid(gbmp3_xr[1], &g[1], 1, used[1], gbmp3_sub, rate8k);
        gbmp3_words(gbmp3_xr[1], gbmp3_sub, sizeof gbmp3_sub);
        S.lines = lines[0]; hybrid(gbmp3_xr[0], &g[0], 0, used[0], gbmp3_sub, rate8k);
        gbmp3_mix(gbmp3_sub, gbmp3_xr[1], 18 * S.n, 0);
      }
      PROF(6, gbmp3_synth(gbmp3_sub, S.n, S.slot, hist, pcm, 1));
    } else for (int c = 0; c < ch; c++) {
      S.lines = lines[c]; PROF(5, hybrid(gbmp3_xr[c], &g[c], c, used[c], gbmp3_sub, rate8k));
      PROF(6, gbmp3_synth(gbmp3_sub, S.n, S.slot, hist + c * 32 * S.n, pcm + c, outch));
    }
    S.slot += 18; pcm += 18 * S.n * outch;
  }
  /* keep the last 511 bytes (from an even place) when a frame may not fit any more */
  if (S.fill > MD_BYTES - 2048u) { uint32_t from = (S.fill - 511u) & ~3u; gbmp3_words(S.md, S.md + from / 2, (S.fill - from + 4) & ~3u); S.fill -= from; }
  if (!ok) return GBMP3_NO_RESERVOIR;
  return GBMP3_OK;
}
