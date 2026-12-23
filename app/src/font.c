/* halimj, 2026. GPL-3.0-or-later, except the included SuperFW glyph
 * lookup and UTF-8 helpers (David Guillen Fandos, GPL-3.0-or-later) and
 * GBAVocab's fold table (GPL-3.0).
 * Text on the screen (screen.h: palette entries in an 8-bit picture), after
 * gbamp3's text.c: glyph lookups once per character into a column buffer,
 * then an ARM column blitter in IWRAM; the 5x7 label font (gbamp3's glyphs); folding. */
#include "font.h"
#include "screen.h"
#include <string.h>
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wold-style-declaration"
#pragma GCC diagnostic ignored "-Wdiscarded-qualifiers"
#include "utf_util.c"
#include "font_render.c"
#pragma GCC diagnostic pop
#undef IWRAM_CODE
#undef IWRAM_BSS
#include "hw.h"
#include "fold_table.h"
#include "arabic_data.h"

extern const unsigned char font_pack_main[];
static const uint32_t empty_pack[2] = {0x00014f46u, 8u};
void *font_base_addr = (void *)font_pack_main;
void *reader_font_base_addr = (void *)empty_pack;

uint32_t utf8_next(const char **s) {
  const unsigned char *p = (const unsigned char *)*s;
  unsigned a = p[0];
  if (a < 0x80) { *s += a ? 1 : 0; return a; }
  unsigned n = a >= 0xc2 && a <= 0xdf ? 1 : a >= 0xe0 && a <= 0xef ? 2 : a >= 0xf0 && a <= 0xf4 ? 3 : 0;
  if (!n) { *s += 1; return 0xfffd; }
  uint32_t cp = a & ((1u << (6 - n)) - 1);
  for (unsigned i = 1; i <= n; i++) {
    unsigned b = p[i];
    if (b < 0x80 || b > 0xbf) { *s += 1; return 0xfffd; }
    cp = cp << 6 | (b & 63);
  }
  if (cp < (n == 1 ? 0x80u : n == 2 ? 0x800u : 0x10000u) || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) { *s += 1; return 0xfffd; }
  *s += n + 1;
  return cp;
}

/* Typographic punctuation absent from the font as its ASCII form. */
static uint32_t display_code(uint32_t c) {
  if (c == 0x2018 || c == 0x2019 || c == 0x201a || c == 0x2032) return '\'';
  if (c == 0x201c || c == 0x201d || c == 0x201e || c == 0x2033) return '"';
  if (c >= 0x2010 && c <= 0x2015) return '-';
  if (c == 0x00a0 || c == 0x2009 || c == 0x202f) return ' ';
  if (c == 0x2026) return '.';
  return c;
}

/* ASCII lookups are cached (the renderer searches its blocks per call). */
static struct { const uint16_t *d; uint8_t w, adv; } ascii[95];
/* ---- Arabic (Ghoulam, CC BY 4.0; gbawiki's tables and shaping) ---- */
static int ar_glyph(uint32_t c) {           /* Ghoulam glyph to draw for c, or -1 */
  if (c >= AR_PUA && c < AR_PUA + AR_GLYPHS) return (int)(c - AR_PUA);
  if (c >= AR_FIRST && c <= AR_LAST && ar_form[c - AR_FIRST][0]) return ar_form[c - AR_FIRST][0];   /* unshaped: alone */
  return -1;
}
static int ar_joins(uint32_t c) {           /* bit 0 joins the letter before, bit 1 the one after; -1: not a letter */
  if (c == 0x6a9) c = 0x643;                /* (Persian / Urdu keheh and yeh: the Arabic letters) */
  if (c == 0x6cc) c = 0x64a;
  return c >= AR_FIRST && c <= AR_LAST && ar_form[c - AR_FIRST][0] ? ar_join[c - AR_FIRST] : -1;
}
static int ar_mark(uint32_t c) {            /* vowel marks and tatweel: not drawn, letters join across them */
  return (c >= 0x610 && c <= 0x61a) || (c >= 0x64b && c <= 0x65f) || c == 0x670 || c == 0x640;
}
static unsigned put_cp(char *o, uint32_t c) {
  if (c < 0x80) { o[0] = (char)c; return 1; }
  if (c < 0x800) { o[0] = (char)(0xc0 | c >> 6); o[1] = (char)(0x80 | (c & 63)); return 2; }
  if (c < 0x10000) { o[0] = (char)(0xe0 | c >> 12); o[1] = (char)(0x80 | (c >> 6 & 63)); o[2] = (char)(0x80 | (c & 63)); return 3; }
  o[0] = (char)(0xf0 | c >> 18); o[1] = (char)(0x80 | (c >> 12 & 63)); o[2] = (char)(0x80 | (c >> 6 & 63)); o[3] = (char)(0x80 | (c & 63));
  return 4;
}

/* The next code point of [p, e), skipping nothing (0 at the end). */
static uint32_t cp_at(const char *p, const char *e, const char **next) {
  if (p >= e || !*p) { *next = p; return 0; }
  uint32_t c = utf8_next(&p);
  *next = p;
  return c;
}
static uint32_t ar_letter(uint32_t c) { return c == 0x6a9 ? 0x643 : c == 0x6cc ? 0x64a : c; }

/* ---- Devanagari (deva_shape.h) ---- */
/* Text that needs shaping starts here: Arabic letters, or Devanagari. */
static int shapes_at(const char *s) {
  const unsigned char *p = (const unsigned char *)s;
  return (*p >= 0xd8 && *p <= 0xdb) || (*p == 0xe0 && (p[1] & 0xfe) == 0xa4);
}
static unsigned dv_put(char *o, const uint16_t *g, unsigned k) {
  for (unsigned i = 0; i < k; i++) {
    *o++ = (char)(0xe0 | g[i] >> 12); *o++ = (char)(0x80 | (g[i] >> 6 & 63)); *o++ = (char)(0x80 | (g[i] & 63));
  }
  return 3 * k;
}
/* The syllable at p as UTF-8 glyph codes in t; its end in the text to *q. */
static unsigned dv_utf8(const char *p, const char *e, char t[DV_MAX_OUT * 3], const char **q) {
  uint16_t in[DV_MAX_IN], g[DV_MAX_OUT];
  unsigned n = 0, used;
  for (const char *r = p; r + 2 < e && n < DV_MAX_IN && (unsigned char)*r >= 0xe0 && (unsigned char)*r < 0xf0 && r[1] && r[2]; r += 3)
    in[n++] = (uint16_t)((r[0] & 15) << 12 | (r[1] & 63) << 6 | (r[2] & 63));
  n = dv_shape(in, n, g, &used);
  *q = p + 3 * used;
  return dv_put(t, g, n);
}

/* (in and out may be the same buffer when out runs ahead of in: then the
 * output stops before it would pass the input still to be read) */
unsigned ar_shape(const char *in, unsigned n, char *out, unsigned max) {
  if (!max) return 0;
  const char *p = in, *e = in + n;
  int same = out <= in && in < out + max;
  unsigned o = 0;
  int joined = 0;
  while (p < e && *p) {
    const char *q;
    uint32_t c = ar_letter(cp_at(p, e, &q));
    char t[DV_MAX_OUT * 3];
    unsigned k;
    int j = ar_joins(c);
    if (j >= 0) {
      int g = -1;
      const char *r = q, *r2;
      uint32_t d = cp_at(r, e, &r2);
      while (d && ar_mark(d)) { r = r2; d = cp_at(r, e, &r2); }
      if (c == 0x644 && d)                       /* lam-alef */
        for (unsigned l = 0; l < 4; l++)
          if (ar_lig[l][0] == d) { g = ar_lig[l][joined ? 2 : 1]; q = r2; break; }
      if (g >= 0) joined = 0;
      else {
        int jn = d ? ar_joins(ar_letter(d)) : -1;
        int after = (j & 2) && (d == 0x200d || (jn >= 0 && (jn & 1)));
        g = ar_form[c - AR_FIRST][(joined && (j & 1) ? 1 : 0) | (after ? 2 : 0)];
        joined = (j & 2) != 0;
      }
      k = put_cp(t, AR_PUA + (uint32_t)g);
    } else if (dv_script(c)) { joined = 0; k = dv_utf8(p, e, t, &q); }
    else if (ar_mark(c)) { p = q; continue; }
    else if (c == 0x200d) { joined = 1; p = q; continue; }
    else if (c == 0x200c || c == 0x200e || c == 0x200f || c == 0x061c) { joined = 0; p = q; continue; }
    else {
      joined = 0;
      if (c >= 0x660 && c <= 0x669) c = '0' + (c - 0x660);        /* Arabic-Indic digits */
      else if (c >= 0x6f0 && c <= 0x6f9) c = '0' + (c - 0x6f0);   /* Persian digits */
      else if (c == 0x60c) c = ',';
      else if (c == 0x61b) c = ';';
      else if (c == 0x61f) c = '?';
      else if (c == 0x66a) c = '%';
      k = put_cp(t, c);
    }
    if (o + k + 1 > max || (same && out + o + k > q)) break;
    memcpy(out + o, t, k);
    o += k;
    p = q;
  }
  out[o] = 0;
  return o;
}

/* Right to left: a simplified Unicode bidi in bidi_line.h (the line's side
 * from its first letter; Latin words and numbers inside Arabic stay left to
 * right; brackets mirrored). */
#define BIDI_RTL(c) (((c) >= 0x600 && (c) <= 0x6ff) || ((c) >= AR_PUA && (c) < AR_PUA + AR_GLYPHS))
#include "bidi_line.h"
unsigned visual_order(uint16_t *cp, unsigned n) {
  static uint8_t lv[256];
  if (n > sizeof lv) n = sizeof lv;
  return (unsigned)bidi_line(cp, lv, 0, n, -1);
}

/* Text with Arabic letters in it: shaped (joined forms) and put in visual
 * order for drawing; anything else is drawn as it is. (Two buffers: a
 * width and a draw of the same string can alternate.) */
const char *bidi_prep(const char *s) {
  const char *p = s;
  for (; *p; p++) if (shapes_at(p)) break;
  if (!*p) return s;
  static char buf[2][260];
  static uint16_t cp[256];
  static unsigned which;
  char *o = buf[which ^= 1];
  unsigned n = ar_shape(s, (unsigned)strlen(s), o, sizeof buf[0]);
  const char *q = o, *e = o + n;
  unsigned k = 0;
  while (q < e && k < 256) { uint32_t c = utf8_next(&q); cp[k++] = c > 0xffff ? 0xfe0f : (uint16_t)c; }
  visual_order(cp, k);
  unsigned m = 0;
  for (unsigned i = 0; i < k && m + 4 < sizeof buf[0]; i++) m += put_cp(o + m, cp[i]);
  o[m] = 0;
  return o;
}

static int glyph(uint32_t c, t_char_render_info *g) {
  int ag = c >= AR_FIRST ? ar_glyph(c) : -1;
  if (ag > 0) {
    g->char_width = ar_adv[ag];
    g->spacing_cols = 0;
    g->nchars = 1;
    g->data[0] = &ar_cols[ar_off[ag]];
    return ar_adv[ag];
  }
  c = display_code(c);
  if (c >= 32 && c < 127) {
    unsigned i = c - 32;
    if (ascii[i].adv) {
      g->char_width = ascii[i].w;
      g->nchars = 1;
      g->data[0] = ascii[i].d;
      g->spacing_cols = (unsigned)ascii[i].adv - ascii[i].w;
      return ascii[i].adv;
    }
  }
  if (!lookup_chptr(c, g)) lookup_chptr(MISSING_CHAR, g);
  int a = (int)(g->char_width + g->spacing_cols);
  if (c >= 32 && c < 127 && g->nchars == 1 && a < 256) {
    ascii[c - 32].d = g->data[0];
    ascii[c - 32].w = (uint8_t)g->char_width;
    ascii[c - 32].adv = (uint8_t)a;
  }
  return a;
}
static unsigned reps(uint32_t c) { return c == 0x2026 ? 3 : 1; }   /* "..." as three dots */

unsigned txt_width(const char *s) {
  s = bidi_prep(s);
  unsigned w = 0;
  while (*s) {
    uint32_t c = utf8_next(&s);
    t_char_render_info g;
    w += (unsigned)glyph(c, &g) * reps(c);
  }
  return w;
}

static uint16_t cols[SCR_W_MAX > 256 ? SCR_W_MAX : 256];

unsigned txt_columns(const char *s, unsigned from, unsigned width, uint16_t *out) {
  s = bidi_prep(s);
  unsigned px = 0, end = from + width, n = 0;
  while (*s && px < end) {
    uint32_t c = utf8_next(&s);
    t_char_render_info g;
    unsigned a = (unsigned)glyph(c, &g);
    for (unsigned r = 0; r < reps(c) && px < end; r++)
      for (unsigned i = 0; i < a && px < end; i++, px++) {
        if (px < from) continue;
        uint16_t bits = 0;
        if (i < g.char_width) {
          bits = g.data[0][i];
          for (unsigned k = 1; k < g.nchars; k++) bits |= g.data[k][i];
        }
        out[px - from] = bits;
        n = px - from + 1;
      }
  }
  for (unsigned k = n; k < width; k++) out[k] = 0;
  return n;
}

/* Column k, bit j -> dst[k + 240 j] (ARM, IWRAM: from ROM this is ~10x slower). */
IWRAM_CODE static void blit_cols8(uint8_t *dst, const uint16_t *c, unsigned n, unsigned fg, unsigned bg, unsigned opaque) {
  for (unsigned k = 0; k < n; k++) {
    unsigned v = c[k];
    uint8_t *d = dst + k;
    if (opaque) {
      for (unsigned j = 0; j < 16; j++, v >>= 1, d += SCR_W) *d = (uint8_t)((v & 1) ? fg : bg);
    } else {
      for (; v; v >>= 1, d += SCR_W)
        if (v & 1) *d = (uint8_t)fg;
    }
  }
}
/* (screen.h: 8-bit picture, palette entries) */
static void blit_cols(int x, int y, const uint16_t *c, unsigned n, uint16_t fg, uint16_t bg, unsigned opaque, unsigned rows) {
  unsigned f = scr_color(fg), b = opaque ? scr_color(bg) : 0;
  blit_cols8(scr + y * SCR_W + x, c, n, f, b, opaque);
  scr_dirty(y, y + (int)rows);
}

static int window(int x, int x0, int x1, unsigned skip, unsigned *from, unsigned *width) {
  if (x0 < 0) x0 = 0;
  if (x1 > SCR_W) x1 = SCR_W;
  int origin = x - (int)skip, start = origin > x0 ? origin : x0;
  if (start >= x1) return -1;
  *from = (unsigned)(start - origin);
  *width = (unsigned)(x1 - start);
  return start;
}

void txt_draw(int x, int y, int x0, int x1, const char *s, unsigned skip, uint16_t fg) {
  if (y < 0 || y > SCR_H - TXT_HEIGHT) return;
  unsigned from, width;
  int start = window(x, x0, x1, skip, &from, &width);
  if (start < 0) return;
  unsigned n = txt_columns(s, from, width, cols);
  blit_cols(start, y, cols, n, fg, 0, 0, 16);
}

void txt_draw_bg(int x, int y, int x0, int x1, const char *s, unsigned skip, uint16_t fg, uint16_t bg) {
  if (y < 0 || y > SCR_H - TXT_HEIGHT) return;
  if (x0 < 0) x0 = 0;
  if (x1 > SCR_W) x1 = SCR_W;
  unsigned from, width;
  int start = window(x, x0, x1, skip, &from, &width);
  if (start < 0) return;
  unsigned bi = scr_color(bg);
  for (int j = 0; j < TXT_HEIGHT; j++)                      /* left of the text */
    for (int i = x0; i < start; i++) scr[(y + j) * SCR_W + i] = (uint8_t)bi;
  txt_columns(s, from, width, cols);
  blit_cols(start, y, cols, width, fg, bg, 1, 16);
}

size_t txt_fit(const char *s, unsigned width, unsigned *whole) {
  unsigned total = txt_width(s);
  if (whole) *whole = total <= width;
  if (total <= width) return strlen(s);
  t_char_render_info g;
  unsigned dots = (unsigned)glyph('.', &g) * 3, w = 0;
  const char *p = s, *last = s;
  while (*p) {
    const char *q = p;
    uint32_t c = utf8_next(&q);
    unsigned a = (unsigned)glyph(c, &g) * reps(c);
    if (w + a + dots > width) break;
    w += a;
    p = q;
    last = p;
  }
  return (size_t)(last - s);
}

/* ---- 5x7 label font (gbamp3's glyphs; g j p q y descend two rows) ---- */
static const unsigned char upper5[36][7] = {{14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},{30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},{14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},{7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},{17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},{30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},{17,17,17,17,17,10,4},{17,17,17,21,21,27,17},{17,17,10,4,10,17,17},{17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
  {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},{30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},{14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},{14,17,17,15,1,1,14}};
static const unsigned char lower5[26][7] = {{0,0,14,1,15,17,15},{16,16,30,17,17,17,30},{0,0,14,17,16,17,14},{1,1,15,17,17,17,15},{0,0,14,17,31,16,14},{6,8,8,28,8,8,8},{0,15,17,17,15,1,14},{16,16,30,17,17,17,17},{4,0,12,4,4,4,14},{2,0,6,2,2,18,12},{16,16,18,20,24,20,18},{12,4,4,4,4,4,14},{0,0,26,21,21,21,21},
  {0,0,30,17,17,17,17},{0,0,14,17,17,17,14},{0,0,30,17,30,16,16},{0,0,15,17,15,1,1},{0,0,22,25,16,16,16},{0,0,15,16,14,1,30},{8,8,28,8,8,9,6},{0,0,17,17,17,19,13},{0,0,17,17,17,10,4},{0,0,17,17,21,21,10},{0,0,17,10,4,10,17},{0,0,17,17,15,1,14},{0,0,31,2,4,8,31}};
static const unsigned char descend5[5][9] = {{0,0,15,17,17,17,15,1,14},{2,0,6,2,2,2,2,18,12},{0,0,30,17,17,17,30,16,16},{0,0,15,17,17,17,15,1,1},{0,0,17,17,17,17,15,1,14}};
static unsigned small_bits(uint32_t c, int j) {
  if (j >= 7) return 0;
  switch (c) {
  case '-': return j == 3 ? 14 : 0;
  case '.': return j == 6 ? 4 : 0;
  case ',': return j == 5 ? 4 : j == 6 ? 8 : 0;
  case ':': return (j == 2 || j == 5) ? 4 : 0;
  case '/': return 1u << (j < 5 ? j : 4);
  case '(': return (j == 0 || j == 6) ? 2 : 4;
  case ')': return (j == 0 || j == 6) ? 8 : 4;
  case '_': return j == 6 ? 31 : 0;
  case '\'': return j < 2 ? 4 : 0;
  case '!': return j == 5 ? 0 : 4;
  case '?': { static const unsigned char q[7] = {14, 17, 1, 2, 4, 0, 4}; return q[j]; }
  case '&': { static const unsigned char a[7] = {12, 18, 20, 8, 21, 18, 13}; return a[j]; }
  case '+': return j == 3 ? 31 : (j >= 1 && j <= 5) ? 4 : 0;
  case '#': return (j == 1 || j == 5) ? 31 : 10;
  case '"': return j < 2 ? 10 : 0;
  case '@': { static const unsigned char at[7] = {14, 17, 23, 21, 23, 16, 14}; return at[j]; }
  case '%': { static const unsigned char pc[7] = {24, 25, 2, 4, 8, 19, 3}; return pc[j]; }
  case '>': { static const unsigned char gt[7] = {8, 4, 2, 1, 2, 4, 8}; return gt[j]; }
  case '<': { static const unsigned char lt[7] = {2, 4, 8, 16, 8, 4, 2}; return lt[j]; }
  case '*': { static const unsigned char st[7] = {0, 4, 21, 14, 21, 4, 0}; return st[j]; }
  case '=': return (j == 2 || j == 4) ? 31 : 0;
  case ';': return j == 2 || j == 5 ? 4 : j == 6 ? 8 : 0;
  default: return 0;
  }
}
static int latin_upper(uint32_t c) {
  if (c >= 0xc0 && c <= 0xde) return c != 0xd7;
  if (c >= 0x100 && c <= 0x137) return !(c & 1);
  if (c >= 0x139 && c <= 0x148) return c & 1;
  if (c >= 0x14a && c <= 0x177) return !(c & 1);
  if (c == 0x178) return 1;
  if (c >= 0x179 && c <= 0x17e) return c & 1;
  return 0;
}
static uint32_t base_letter(uint32_t c) {
  c = fx_plain(c);
  if (c < 0x80) return c;
  unsigned lo = 0, hi = FOLD_MAPPINGS;
  while (lo < hi) {
    unsigned m = (lo + hi) / 2;
    if (fold_mappings[m].from < c) lo = m + 1; else hi = m;
  }
  if (lo < FOLD_MAPPINGS && fold_mappings[lo].from == c) {
    uint32_t b = fold_mappings[lo].to;
    return latin_upper(c) && b >= 'a' && b <= 'z' ? b - 32 : b;
  }
  return '?';
}
#define SMALL_ADVANCE 6
unsigned small_width(const char *s) {
  unsigned w = 0;
  while (*s) { utf8_next(&s); w += SMALL_ADVANCE; }
  return w ? w - 1 : 0;
}
static void small_cols(uint32_t c, uint16_t col[5]) {
  unsigned char r[9];
  const unsigned char *t = 0;
  unsigned rows = 7;
  static const char desc[] = "gjpqy";
  for (unsigned k = 0; k < 5; k++)
    if (c == (uint32_t)desc[k]) { t = descend5[k]; rows = 9; }
  if (!t) {
    if (c >= 'a' && c <= 'z') t = lower5[c - 'a'];
    else if (c >= 'A' && c <= 'Z') t = upper5[c - 'A'];
    else if (c >= '0' && c <= '9') t = upper5[26 + c - '0'];
    else { for (int j = 0; j < 7; j++) r[j] = (unsigned char)small_bits(c, j); t = r; }
  }
  for (unsigned x = 0; x < 5; x++) {
    unsigned m = 0;
    for (unsigned j = 0; j < rows; j++)
      if (t[j] >> (4 - x) & 1) m |= 1u << j;
    col[x] = (uint16_t)m;
  }
}
void small_draw(int x, int y, const char *s, uint16_t color) {
  if (x < 0 || y < 0 || y > SCR_H - SMALL_HEIGHT) return;
  unsigned n = 0;
  while (*s && x + (int)n + 5 <= SCR_W) {
    uint32_t c = base_letter(utf8_next(&s));
    small_cols(c, cols + n);
    cols[n + 5] = 0;
    n += SMALL_ADVANCE;
  }
  if (x + (int)n > SCR_W) n = (unsigned)(SCR_W - x);
  blit_cols(x, y, cols, n, color, 0, 0, 16);
}

/* ---- subtitle fonts ---- */
const uint8_t font_rows[3] = {SMALL_HEIGHT, 12, 16};
/* The columns of a SuperFW glyph (16 rows, or merged to 12) after n others (IWRAM: this runs for every character of a subtitle). */
IWRAM_CODE static unsigned glyph_cols(uint16_t *out, const t_char_render_info *g, unsigned a, unsigned medium) {
  for (unsigned i = 0; i < a; i++) {
    unsigned v = 0;
    if (i < g->char_width)
      for (unsigned j = 0; j < g->nchars; j++) v |= g->data[j][i];
    if (medium)                                    /* rows 0+1, 4+5, 10+11, 13+14 merged */
      v = ((v | v >> 1) & 1) | (v >> 1 & 6) | ((v >> 4 | v >> 5) & 1) << 3 | (v >> 2 & 0xF0) | ((v >> 10 | v >> 11) & 1) << 8 |
          (v >> 3 & 0x200) | ((v >> 13 | v >> 14) & 1) << 10 | (v >> 4 & 0x800);
    out[i] = (uint16_t)v;
  }
  return a;
}
unsigned font_advance(unsigned f, uint32_t c) {
  c = display_code(c);
  unsigned r = reps(c);
  if (r > 1) c = '.';
  if (f == FONT_SMALL) {
    if (c != ' ' && c != '?' && base_letter(c) == '?') return 0;
    return SMALL_ADVANCE * r;
  }
  t_char_render_info g;
  unsigned a = (unsigned)glyph(c, &g);
  return (a > 32 ? 32 : a) * r;
}

unsigned font_glyph(unsigned f, uint32_t c, uint16_t *out) {
  c = display_code(c);
  unsigned r = reps(c), n = 0;
  if (r > 1) c = '.';
  for (unsigned k = 0; k < r; k++) {
    if (f == FONT_SMALL) {
      uint32_t b = c == ' ' ? ' ' : base_letter(c);
      if (b == '?' && c != '?') return 0;
      small_cols(b, out + n);
      out[n + 5] = 0;
      n += SMALL_ADVANCE;
      continue;
    }
    t_char_render_info g;
    unsigned a = (unsigned)glyph(c, &g);
    if (a > 32) a = 32;
    n += glyph_cols(out + n, &g, a, f == FONT_MEDIUM);
  }
  return n;
}

/* ---- folding (GBAVocab's dictionary_fold, as gbamp3) ---- */
struct fold { const char *p; int latin; };
static uint32_t fold_next(struct fold *f) {
  for (;;) {
    uint32_t c = utf8_next(&f->p);
    if (!c) { f->latin = 0; return 0; }
    if (f->latin && c >= 0x300 && c <= 0x36f) continue;    /* a combining accent after a Latin letter */
    if (c >= 0xc0 && c <= 0x1eff) {
      unsigned lo = 0, hi = FOLD_MAPPINGS;
      while (lo < hi) {
        unsigned m = (lo + hi) / 2;
        if (fold_mappings[m].from < c) lo = m + 1; else hi = m;
      }
      if (lo < FOLD_MAPPINGS && fold_mappings[lo].from == c) c = fold_mappings[lo].to;
    }
    if (c >= 'A' && c <= 'Z') c += 32;
    else if ((c >= 0x391 && c <= 0x3a9) || (c >= 0x410 && c <= 0x42f)) c += 32;
    else if (c >= 0x400 && c <= 0x40f) c += 80;
    f->latin = c >= 'a' && c <= 'z';
    return c;
  }
}
int fold_compare(const char *a, const char *b) {
  struct fold x = {a, 0}, y = {b, 0};
  for (;;) {
    uint32_t p = fold_next(&x), q = fold_next(&y);
    if (p != q) return p < q ? -1 : 1;
    if (!p) return strcmp(a, b);
  }
}

unsigned line_width(unsigned f, const char *s) {
  unsigned w = 0;
  while (*s) w += font_advance(f, utf8_next(&s));
  return w;
}

void font_draw(unsigned f, int x, int y, const char *s, uint16_t fg) {
  static uint16_t gc[96];
  if (x < 0 || y < 0 || y > SCR_H - (int)font_rows[f]) return;
  while (*s && x < SCR_W) {
    unsigned n = font_glyph(f, utf8_next(&s), gc);
    if (x + (int)n > SCR_W) n = (unsigned)(SCR_W - x);
    if (n) blit_cols(x, y, gc, n, fg, 0, 0, font_rows[f]);
    x += (int)n;
  }
}
