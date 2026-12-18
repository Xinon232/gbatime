/* halimj, 2026. GPL-3.0-or-later.
 * gbatime on the 3DS: the other sound formats by their extension (gbamp3's
 * ext_meta.c ext_kind; .mp4 too, as gbamp3: its sound track). */
#include <string.h>
#include "ext_audio.h"
static int ends(const char *s, const char *e) {
  size_t n = strlen(s), m = strlen(e);
  if (n <= m || s[n - m - 1] != '.') return 0;
  for (size_t i = 0; i < m; i++) {
    char c = s[n - m + i];
    if (c >= 'A' && c <= 'Z') c += 32;
    if (c != e[i]) return 0;
  }
  return 1;
}
unsigned ext_kind(const char *name) {
  if (ends(name, "flac")) return FORMAT_FLAC;
  if (ends(name, "wav")) return FORMAT_WAV;
  if (ends(name, "ogg") || ends(name, "oga")) return FORMAT_VORBIS;
  if (ends(name, "opus")) return FORMAT_OPUS;
  if (ends(name, "m4a") || ends(name, "mp4")) return FORMAT_M4A;
  if (ends(name, "aac")) return FORMAT_AAC;
  return 0;
}
