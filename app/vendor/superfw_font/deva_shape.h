/* Devanagari (Hindi, Marathi, Sanskrit, Nepali): a syllable's characters into
 * the glyph codes that draw it, in screen order. halimj, 2026, GPL-3.0-or-later.
 *
 * Every code is one cell with its own advance (private-use characters,
 * font_deva.h draws them), marks included: a cell is a letter with at most
 * one sign above and one below. So text made of these codes is measured, cut
 * and drawn like any other text.
 *   - the short i goes before the syllable (its arc reaches over to the letter)
 *   - r + virama before a letter: the reph over the syllable's end
 *   - r after a virama: the rakar stroke under the letter
 *   - conjuncts with a form of their own (ksha, jnya, tra, shra, dda, ...)
 *   - the other letters before a virama: their half form, or the virama shown
 *     when a letter has none, or a ZWNJ asks for it
 *   - Marathi eyelash r (U+0931 + virama, or r + virama + ZWJ)
 * Used from C and C++; each app keeps its copy with font_deva.h. */
#ifndef DEVA_SHAPE_H
#define DEVA_SHAPE_H
#include <stdint.h>

enum {  /* letters that take signs above and below */
  DB_KA, DB_KHA, DB_GA, DB_GHA, DB_NGA, DB_CA, DB_CHA, DB_JA, DB_JHA, DB_NYA, DB_TTA, DB_TTHA, DB_DDA, DB_DDHA, DB_NNA, DB_TA, DB_THA,
  DB_DA, DB_DHA, DB_NA, DB_PA, DB_PHA, DB_BA, DB_BHA, DB_MA, DB_YA, DB_RA, DB_LA, DB_LLA, DB_VA, DB_SHA, DB_SSA, DB_SA, DB_HA,
  DB_QA, DB_KHHA, DB_GHHA, DB_ZA, DB_DDDHA, DB_RHA, DB_FA, DB_YYA, DB_NNNA, DB_RRA, DB_LLLA,          /* with a dot */
  DB_KSHA, DB_GYA, DB_TRA, DB_SHRA, DB_TTA2, DB_DDA2, DB_DDHA2, DB_DVA, DB_DYA, DB_DMA, DB_TT2, DB_TTTH, DB_DD2,
  DB_HMA, DB_HNA, DB_HYA, DB_HVA, DB_RU, DB_RUU, DB_BLANK, DB_COUNT };
enum {  /* with signs above only */
  DV_A, DV_AA, DV_I, DV_U, DV_UU, DV_R, DV_E, DV_OM, DV_AAM, DV_COUNT };
enum {  /* above */
  DA_NONE, DA_E, DA_AI, DA_N, DA_M, DA_C, DA_EN, DA_AIN, DA_CN, DA_EM, DA_AIM, DA_R, DA_RE, DA_RAI, DA_RN, DA_REN, DA_RAIN,
  DA_I, DA_IN, DA_IR, DA_IM, DA_COUNT };
enum { DU_NONE, DU_U, DU_UU, DU_RI, DU_HAL, DU_RAK, DU_RAKU, DU_RAKUU, DU_COUNT };   /* below */
enum {  /* whole cells */
  DC_I, DC_II, DC_IIN, DC_IIM, DC_IIR, DC_IIRN, DC_VISARGA, DC_EYELASH, DC_AVA, DC_DANDA, DC_DDANDA, DC_ABBR,
  DC_0, DC_COUNT = DC_0 + 10 };
/* above signs that can meet one below */
static const uint8_t dv_ab_red[DA_COUNT] = {0, 1, 2, 3, 4, 0, 5, 2, 3, 5, 2, 6, 1, 2, 6, 5, 2, 7, 8, 7, 7};
static const uint8_t dv_ab_full[9] = {DA_NONE, DA_E, DA_AI, DA_N, DA_M, DA_EN, DA_R, DA_I, DA_IN};
#define DV_PAIRS ((int)DA_COUNT + ((int)DU_COUNT - 1) * 9)
#define DV_VOWELS (DB_COUNT * DV_PAIRS)
#define DV_HALF (DV_VOWELS + (int)DV_COUNT * DA_COUNT)
#define DV_CELLS (DV_HALF + DB_COUNT * 2)
#define DV_CODES (DV_CELLS + DC_COUNT)
/* U+E000..E7FF, U+E880.. (the shaped Arabic is at U+E800) */
#define DV_CODE(i) ((uint16_t)((i) < 0x800 ? 0xe000 + (i) : 0xe080 + (i)))
static inline int dv_index(uint32_t c) {
  if (c >= 0xe000 && c < 0xe800) return (int)(c - 0xe000);
  if (c >= 0xe880 && c < 0xe080 + DV_CODES) return (int)(c - 0xe080);
  return -1;
}
static inline int dv_script(uint32_t c) { return c >= 0x900 && c <= 0x97f; }
/* a sign that belongs to the letter before it (nukta, vowel signs, virama, ...) */
static inline int dv_sign(uint32_t c) {
  return (c >= 0x900 && c <= 0x903) || (c >= 0x93a && c <= 0x94f && c != 0x93d) || (c >= 0x951 && c <= 0x957) || c == 0x962 || c == 0x963;
}
static inline uint16_t dv_cons(int b, int above, int below) {
  return DV_CODE(b * DV_PAIRS + (below ? DA_COUNT + (below - 1) * 9 + dv_ab_red[above] : above));
}
static inline int dv_nukta(int b) {
  switch (b) {
  case DB_KA: return DB_QA; case DB_KHA: return DB_KHHA; case DB_GA: return DB_GHHA; case DB_JA: return DB_ZA;
  case DB_DDA: return DB_DDDHA; case DB_DDHA: return DB_RHA; case DB_PHA: return DB_FA; case DB_YA: return DB_YYA;
  case DB_NA: return DB_NNNA; case DB_RA: return DB_RRA; case DB_LLA: return DB_LLLA;
  }
  return b;
}
static inline int dv_consonant(uint32_t c) {      /* DB_..., or -1 */
  if (c >= 0x915 && c <= 0x939) {
    static const uint8_t t[0x25] = {
      DB_KA, DB_KHA, DB_GA, DB_GHA, DB_NGA, DB_CA, DB_CHA, DB_JA, DB_JHA, DB_NYA, DB_TTA, DB_TTHA, DB_DDA, DB_DDHA, DB_NNA, DB_TA, DB_THA,
      DB_DA, DB_DHA, DB_NA, DB_NNNA, DB_PA, DB_PHA, DB_BA, DB_BHA, DB_MA, DB_YA, DB_RA, DB_RRA, DB_LA, DB_LLA, DB_LLLA, DB_VA, DB_SHA,
      DB_SSA, DB_SA, DB_HA};
    return t[c - 0x915];
  }
  if (c >= 0x958 && c <= 0x95f) return DB_QA + (int)(c - 0x958);
  switch (c) {                                    /* Sindhi: the letters without the bar below */
  case 0x97b: return DB_GA; case 0x97c: return DB_JA; case 0x97e: return DB_DDA; case 0x97f: return DB_BA; }
  return -1;
}
/* a half form: the letter without its stem */
static inline int dv_has_half(int b) {
  switch (b) {
  case DB_NGA: case DB_CHA: case DB_TTA: case DB_TTHA: case DB_DDA: case DB_DDHA: case DB_DA: case DB_RA: case DB_LLA: case DB_HA:
  case DB_DDDHA: case DB_RHA: case DB_RRA: case DB_LLLA: case DB_DDA2: case DB_DVA: case DB_TT2: case DB_TTTH: case DB_DD2: case DB_HNA:
  case DB_HVA: case DB_RU: case DB_RUU: case DB_BLANK: return 0;
  }
  return 1;
}
static inline int dv_ligature(int a, int b) {
  switch (a) {
  case DB_KA: return b == DB_SSA ? DB_KSHA : -1;
  case DB_JA: return b == DB_NYA ? DB_GYA : -1;
  case DB_TA: return b == DB_RA ? DB_TRA : b == DB_TA ? DB_TTA2 : -1;
  case DB_SHA: return b == DB_RA ? DB_SHRA : -1;
  case DB_DA: return b == DB_DA ? DB_DDA2 : b == DB_DHA ? DB_DDHA2 : b == DB_VA ? DB_DVA : b == DB_YA ? DB_DYA : b == DB_MA ? DB_DMA : -1;
  case DB_TTA: return b == DB_TTA ? DB_TT2 : b == DB_TTHA ? DB_TTTH : -1;
  case DB_DDA: return b == DB_DDA ? DB_DD2 : -1;
  case DB_HA: return b == DB_MA ? DB_HMA : b == DB_NA ? DB_HNA : b == DB_YA ? DB_HYA : b == DB_VA ? DB_HVA : -1;
  default: return -1;
  }
}
#define DV_MAX_IN 16   /* characters looked at */
#define DV_MAX_OUT 14
/* One syllable (or sign, digit) at in[0..n): its codes to out (at most
 * DV_MAX_OUT, never more than characters used), their number returned;
 * *used: characters taken. in[0] must be dv_script(). */
static inline unsigned dv_shape(const uint16_t *in, unsigned n, uint16_t *out, unsigned *used) {
  unsigned p = 0, o = 0, k = 0;
  uint8_t c[6], join[6];         /* the letters, and what follows each: 0 none, 1 virama, 2 virama + ZWJ, 3 virama + ZWNJ */
  int vowel = -1, reph = 0, above = 0 /* DA_E, DA_AI, DA_C, */, below = 0, tail = -1 /* 0 aa, 1 ii */, pre_i = 0, nasal = 0, visarga = 0;
  uint32_t a = in[0];
  if (n > DV_MAX_IN) n = DV_MAX_IN;
  if (a == 0x93d || a == 0x964 || a == 0x965 || (a >= 0x966 && a <= 0x970)) {
    out[0] = DV_CODE(DV_CELLS + (a == 0x93d ? DC_AVA : a == 0x964 ? DC_DANDA : a == 0x965 ? DC_DDANDA : a == 0x970 ? DC_ABBR : DC_0 + (int)(a - 0x966)));
    *used = 1;
    return 1;
  }
  for (;;) {                     /* letter [nukta] virama letter ... */
    int b = p < n ? dv_consonant(in[p]) : -1;
    if (b < 0) break;
    p++;
    if (p < n && in[p] == 0x93c) { b = dv_nukta(b); p++; }
    c[k] = (uint8_t)b; join[k] = 0;
    k++;
    if (p >= n || in[p] != 0x94d) break;
    p++;
    join[k - 1] = 1;
    if (p < n && in[p] == 0x200d) { join[k - 1] = 2; p++; }
    else if (p < n && in[p] == 0x200c) { join[k - 1] = 3; p++; }
    if (k == 6 || p + 4 > DV_MAX_IN) break;
  }
  if (!k) {                      /* a vowel, or signs without a letter */
    static const uint8_t t[16] = {DV_A, DV_AA, DV_I, DV_I | 32, DV_U, DV_UU, DV_R, DV_U | 128, DV_E | 96, DV_E, DV_E, DV_E | 64,
                                    DV_AA | 96, DV_AA | 160, DV_AA | 160, DV_AA | 192};
    if (a == 0x904) a = 0x905;
    if (a == 0x960) a = 0x90b;
    if (a == 0x961) a = 0x90c;
    if (a == 0x972) { vowel = DV_A; above = DA_C; p = 1; }
    else if (a >= 0x973 && a <= 0x977) { vowel = a == 0x973 || a == 0x974 ? DV_A : a >= 0x976 ? DV_A : DV_AA; p = 1; }
    else if (a == 0x950) { vowel = DV_OM; p = 1; }
    else if (a >= 0x905 && a <= 0x914 && a != 0x90c) {
      unsigned i = a - 0x905;    /* (0x90c has no form of its own) */
      vowel = t[i] & 31;
      switch (t[i] >> 5) { case 1: reph = 1; break; case 2: above = DA_E; break; case 3: above = DA_C; break; case 5: above = DA_E; break; case 6: above = DA_AI; break; default: break; }
      p = 1;
    } else if (!dv_sign(a)) { out[0] = dv_cons(DB_BLANK, 0, 0); *used = 1; return 1; }
  }
  if (k > 1 && c[0] == DB_RA && join[0] == 1) {         /* reph */
    reph = 1;
    for (unsigned i = 1; i < k; i++) { c[i - 1] = c[i]; join[i - 1] = join[i]; }
    k--;
  }
  /* the signs after it */
  for (; p < n; p++) {
    uint32_t s = in[p];
    if (s == 0x93e || s == 0x93b) tail = 0;
    else if (s == 0x93f) pre_i = 1;
    else if (s == 0x940) tail = 1;
    else if (s == 0x941 || s == 0x956) below = DU_U;
    else if (s == 0x942 || s == 0x957) below = DU_UU;
    else if (s == 0x943 || s == 0x944 || s == 0x962 || s == 0x963) below = DU_RI;
    else if (s == 0x945 || s == 0x955) above = DA_C;
    else if (s == 0x946 || s == 0x947 || s == 0x94e) above = DA_E;
    else if (s == 0x948) above = DA_AI;
    else if (s == 0x949) { tail = 0; above = DA_C; }
    else if (s == 0x94a || s == 0x94b || s == 0x93a) { tail = 0; above = DA_E; }
    else if (s == 0x94c || s == 0x94f) { tail = 0; above = DA_AI; }
    else if (s == 0x902) nasal = 1;
    else if (s == 0x901 || s == 0x900) nasal = 2;
    else if (s == 0x903) { visarga = 1; p++; break; }
    else if (s == 0x94d) below = below ? below : DU_HAL;                   /* (after a vowel sign: rare) */
    else if (s == 0x93c || (s >= 0x951 && s <= 0x954) || s == 0x93b) {}     /* (Vedic accents: not drawn) */
    else break;
  }
  *used = p ? p : 1;
  /* the sign above: [reph] [e, ai, candra] [anusvara, candrabindu] */
  int up;
  if (nasal == 2) up = above == DA_E ? DA_EM : above == DA_AI ? DA_AIM : reph ? DA_RN : DA_M;
  else if (above == DA_C) up = nasal ? DA_CN : DA_C;
  else up = (above == DA_E ? (nasal ? DA_EN : DA_E) : above == DA_AI ? (nasal ? DA_AIN : DA_AI) : (nasal ? DA_N : DA_NONE));
  if (reph && nasal != 2 && above != DA_C) up = above == DA_E ? (nasal ? DA_REN : DA_RE) : above == DA_AI ? (nasal ? DA_RAIN : DA_RAI) : nasal ? DA_RN : DA_R;
  unsigned at_i = 0;                             /* the short i's place: first, or after a letter with a visible virama */
  if (pre_i) { up = reph ? DA_IR : nasal == 2 ? DA_IM : nasal ? DA_IN : DA_I; }
  int over = tail >= 0 ? 0 : up;                 /* on the last letter, or on the vowel sign after it */
  if (vowel >= 0) out[o++] = DV_CODE(DV_VOWELS + vowel * DA_COUNT + (int)over);
  else if (!k) {                                 /* signs alone: on an empty letter (not for a lone vowel sign beside it) */
    if (tail < 0 && !pre_i && (up || below)) out[o++] = dv_cons(DB_BLANK, over, below);
  } else {
    for (unsigned i = 0; i < k; i++) {
      int b = c[i], j = join[i];
      while (i + 1 < k && j == 1) {              /* a form for the two together */
        int l = dv_ligature(b, c[i + 1]);
        if (l < 0) break;
        b = l;
        j = join[++i];
      }
      int rak = 0;
      if (i + 1 < k && j == 1 && c[i + 1] == DB_RA && b != DB_RA) { rak = 1; j = join[++i]; }
      int last = i + 1 >= k;
      if (last && !j) {
        int u = below;
        if (rak) u = below == DU_U ? DU_RAKU : below == DU_UU ? DU_RAKUU : DU_RAK;
        else if (b == DB_RA && (below == DU_U || below == DU_UU)) { b = below == DU_U ? DB_RU : DB_RUU; u = 0; }
        out[o++] = dv_cons(b, over, u);
      } else if ((b == DB_RRA || b == DB_RA) && (j == 2 || (b == DB_RRA && !last))) out[o++] = DV_CODE(DV_CELLS + DC_EYELASH);
      else if (!rak && dv_has_half(b) && (j == 2 || (j == 1 && !last))) out[o++] = DV_CODE(DV_HALF + b * 2 + (pre_i ? 1 : 0));
      else {
        out[o++] = dv_cons(b, last ? over : 0, rak ? DU_RAK : DU_HAL);
        if (!last) {
          for (; at_i < o; at_i++) {               /* (no arc over what now stands before the i) */
            int x = dv_index(out[at_i]);
            if (x >= DV_HALF && x < DV_CELLS) out[at_i] = DV_CODE(DV_HALF + ((x - DV_HALF) & ~1));
          }
        }
      }
    }
  }
  if (pre_i) {
    for (unsigned i = o++; i > at_i; i--) out[i] = out[i - 1];
    out[at_i] = DV_CODE(DV_CELLS + DC_I);
  }
  if (tail == 0) out[o++] = DV_CODE(DV_VOWELS + (int)DV_AAM * DA_COUNT + up);
  else if (tail == 1) out[o++] = DV_CODE(DV_CELLS + (reph ? (nasal ? DC_IIRN : DC_IIR) : nasal == 2 ? DC_IIM : nasal ? DC_IIN : DC_II));
  if (visarga) out[o++] = DV_CODE(DV_CELLS + DC_VISARGA);
  if (!o) out[o++] = dv_cons(DB_BLANK, 0, 0);
  return o;
}
#endif
