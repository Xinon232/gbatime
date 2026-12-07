/* Halim Jarrar, 2026. GPL-3.0-or-later. The IWRAM overlay place (iwov.h). */
#include <stdint.h>
#include "iwov.h"
#include "stats.h"

extern uint32_t __overlay_start[], __load_start_ov_gac[], __load_stop_ov_gac[], __load_start_ov_mp3[], __load_stop_ov_mp3[];
static unsigned now;

void iwov_use(unsigned which) {
  if (which == now || which == IWOV_NONE) return;
  const uint32_t *a = which == IWOV_MP3 ? __load_start_ov_mp3 : __load_start_ov_gac;
  const uint32_t *b = which == IWOV_MP3 ? __load_stop_ov_mp3 : __load_stop_ov_gac;
  uint32_t *d = __overlay_start;
  now = IWOV_NONE;
  while (a < b) *d++ = *a++;
  __asm__ volatile("" ::: "memory");
  now = which;
  STATS->iwov = which;
}

unsigned iwov_now(void) { return now; }
