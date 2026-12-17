/* One line in screen order: a simplified Unicode bidi (as gbareader and
 * gbavocab). Arabic runs right to left; Latin words and numbers inside them
 * stay left to right; spaces and punctuation take the side of the letters
 * around them (the paragraph's side between two different ones); brackets
 * are mirrored inside Arabic. Shared by gbamp3, gbatime, gbavideo and gbawiki
 * (each keeps its own copy).
 *
 * BIDI_RTL(c) must be defined before including: an Arabic code point (raw, or
 * a shaped glyph in the app's private-use range). */
#ifndef BIDI_LINE_H
#define BIDI_LINE_H
#include <stdint.h>

/* 0 left to right, 1 right to left, 2 a digit, 3 neutral. */
static unsigned bidi_class(uint32_t c) {
  if ((c >= '0' && c <= '9') || (c >= 0x660 && c <= 0x669) || (c >= 0x6f0 && c <= 0x6f9)) return 2;
  if (BIDI_RTL(c)) return 1;
  if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) return 0;
  if (c >= 0xc0 && c != 0xd7 && c != 0xf7 && !(c >= 0x2000 && c <= 0x206f) && c != 0x200c && c != 0x200d &&
      !(c >= 0xfe00 && c <= 0xfe0f) && c != 0xfeff) return 0;
  return 3;
}
static uint16_t bidi_mirror(uint16_t c) {
  switch (c) { case '(': return ')'; case ')': return '('; case '[': return ']'; case ']': return '[';
               case '{': return '}'; case '}': return '{'; case '<': return '>'; case '>': return '<';
               case 0xab: return 0xbb; case 0xbb: return 0xab; }
  return c;
}
/* The paragraph side of a line: 1 when its first letter is Arabic, else 0. */
static int bidi_base(const uint16_t *cp, unsigned n) {
  for (unsigned i = 0; i < n; i++) { unsigned d = bidi_class(cp[i]); if (d < 2) return (int)d; }
  return 0;
}
/* cp[0..n) reordered in place (lv: n bytes of scratch; tag: n bytes carried
 * along with each code point, or 0). base 0 / 1, or -1: from the line's first
 * letter. Returns 1 when anything right to left was found. */
static int bidi_line(uint16_t *cp, uint8_t *lv, uint8_t *tag, unsigned n, int base) {
  int any = 0;
  for (unsigned i = 0; i < n; i++) { lv[i] = (uint8_t)bidi_class(cp[i]); if (lv[i] == 1) any = 1; }
  if (!any) return 0;
  if (base < 0) base = bidi_base(cp, n);
  for (unsigned i = 0, strong = (unsigned)base; i < n; i++)   /* a number goes with the letter before it */
    if (lv[i] < 2) strong = lv[i];
    else if (lv[i] == 2) lv[i] = strong ? 4 : 0;
  for (unsigned i = 0; i < n; ) {                 /* neutrals: the side of both neighbours, else the paragraph's */
    if (lv[i] != 3) { i++; continue; }
    unsigned j = i;
    while (j < n && lv[j] == 3) j++;
    int prev = i ? lv[i - 1] & 1 || lv[i - 1] == 4 : base, next = j < n ? lv[j] == 1 || lv[j] == 4 : base;
    uint8_t d = (uint8_t)(prev == next ? prev : base);
    for (; i < j; i++) lv[i] = d;
  }
  for (unsigned i = 0; i < n; i++) {               /* levels: Arabic 1, Latin and numbers inside it 2 */
    if (lv[i] == 4) lv[i] = 2;
    else if (lv[i] == 0) lv[i] = base ? 2 : 0;
    else cp[i] = bidi_mirror(cp[i]);
  }
  for (unsigned level = 2; level >= 1; level--)    /* reverse each run at that level or above */
    for (unsigned i = 0; i < n; ) {
      if (lv[i] < level) { i++; continue; }
      unsigned j = i;
      while (j < n && lv[j] >= level) j++;
      for (unsigned a = i, z = j - 1; a < z; a++, z--) {
        uint16_t t = cp[a]; cp[a] = cp[z]; cp[z] = t;
        uint8_t l = lv[a]; lv[a] = lv[z]; lv[z] = l;
        if (tag) { l = tag[a]; tag[a] = tag[z]; tag[z] = l; }
      }
      i = j;
    }
  return 1;
}
#endif
