/* halimj, 2026. GPL-3.0-or-later. Settings and alarms on the card (save.h), after gbavideo's save.c. */
#include "save.h"
#include <string.h>
#include "ff.h"
#include "stats.h"

struct save_image save;
const uint8_t snooze_minutes[3] = {2, 5, 10};      /* 6.3: 2 min new, 9 min gone */
static const char *const slot_names[2] = {SAVE_DIR "/SAVE0.DAT", SAVE_DIR "/SAVE1.DAT"};
static unsigned newest = 1;          /* the next save goes to newest ^ 1 */
static FIL sf;
static struct save_image other;

static uint32_t fnv(const void *p, unsigned n) {
  const uint8_t *b = p;
  uint32_t h = 2166136261u;
  while (n--) h = (h ^ *b++) * 16777619u;
  return h;
}

static void defaults(void) {
  memset(&save, 0, sizeof save);
  memcpy(save.magic, "GBTSAVE1", 8);
  save.set.snooze = 1;
  save.set.count_m = 5;
  save.set.layout = 3;
  save.set.clock_font = 1;          /* 6.1: SuperFW */
  save.set.seconds = 1;
}

static int read_slot(unsigned i, struct save_image *img) {
  UINT got = 0;
  if (f_open(&sf, slot_names[i], FA_READ) != FR_OK) return 0;
  int ok = f_read(&sf, img, sizeof *img, &got) == FR_OK && got == sizeof *img;
  f_close(&sf);
  return ok && !memcmp(img->magic, "GBTSAVE1", 8) && img->checksum == fnv(img, sizeof *img - 4);
}

static void sanitize(void) {
  struct settings *s = &save.set;
  if (s->time_format > 1) s->time_format = FMT_24H;
  if (s->snooze > 2) s->snooze = 1;
  if (s->correction > 60 || s->correction < -60) s->correction = 0;
  if (s->rtc > 1) s->rtc = 0;
  if (s->clock_font > 1) s->clock_font = 0;
  if (s->rtc_probed > 1) s->rtc_probed = 1;
  if (s->layout == 0) {                    /* saved before 6.0 */
    static const uint8_t lock_map[9] = {0, 1, 2, 3, 4, 0, 0, 5, 6};   /* Drifting and Info panel are gone: Clock light */
    s->lock_style = s->lock_style < 9 ? lock_map[s->lock_style] : 0;
    for (unsigned i = 0; i < MAX_ALARMS; i++)
      if (!strcmp(save.alarm[i].sound, "*wake")) save.alarm[i].sound[0] = 0;   /* Motivation: now the default ("") */
    if (!strcmp(save.countdown_sound, "*wake")) save.countdown_sound[0] = 0;
    s->layout = 1;
  }
  if (s->layout == 1) {                    /* saved by 6.0 */
    if (s->lock_style == 5 || s->lock_style == 6) s->lock_style = 0;   /* Night and Sunrise are gone: Clock light */
    s->clock_font = 1;                     /* SuperFW is the clock's font now */
    s->seconds = 1;
    s->layout = 2;
  }
  if (s->layout == 2) {                    /* saved by 6.1 / 6.2: snooze 5 / 9 / 10 min -> 5 / 10 / 10 min */
    s->snooze = s->snooze == 0 ? 1 : 2;
    s->layout = 3;
  }
  if (s->layout != 3) s->layout = 3;
  if (s->lock_style > 6) s->lock_style = 0;   /* (6: Black, 6.4) */
  if (s->seconds > 1) s->seconds = 1;
  if (s->count_h > 23 || s->count_m > 59 || s->count_s > 59) { s->count_h = s->count_s = 0; s->count_m = 5; }
  for (unsigned i = 0; i < MAX_ALARMS; i++) {
    struct alarm *a = &save.alarm[i];
    if (a->used > 1 || a->minute >= 1440) memset(a, 0, sizeof *a);
    if (a->on > 1) a->on = 1;
    a->sound[SOUND_NAME - 1] = 0;
  }
  save.countdown_sound[SOUND_NAME - 1] = 0;
  alarm_sort();
}

int save_load(void) {
  int va = read_slot(0, &save), vb = read_slot(1, &other);
  if (!va && !vb) { defaults(); newest = 1; return -1; }
  newest = vb && (!va || other.generation > save.generation);
  if (newest) memcpy(&save, &other, sizeof save);
  sanitize();
  return (int)newest;
}

int save_write(void) {
  unsigned slot = newest ^ 1;
  save.generation++;
  save.checksum = fnv(&save, sizeof save - 4);
  int e = 0;
  FRESULT r = f_mkdir(ROOT);
  if (r != FR_OK && r != FR_EXIST) e = 1;
  r = f_mkdir(SAVE_DIR);
  if (r != FR_OK && r != FR_EXIST) e = 1;
  UINT put = 0;
  if (!e && f_open(&sf, slot_names[slot], FA_WRITE | FA_OPEN_ALWAYS) == FR_OK) {
    if (f_write(&sf, &save, sizeof save, &put) != FR_OK || put != sizeof save) e = 1;
    if (!e && f_size(&sf) > sizeof save && f_truncate(&sf) != FR_OK) e = 1;
    if (f_close(&sf) != FR_OK) e = 1;
  } else {
    e = 1;
  }
  if (e) { save.generation--; STATS->saves_failed++; return -1; }
  newest = slot;
  STATS->saves_ok++;
  return 0;
}

unsigned alarm_count(void) {
  unsigned n = 0;
  while (n < MAX_ALARMS && save.alarm[n].used) n++;
  return n;
}

/* Used alarms first, by time (insertion sort; ten at most). */
void alarm_sort(void) {
  for (unsigned i = 1; i < MAX_ALARMS; i++) {
    struct alarm t = save.alarm[i];
    unsigned j = i;
    while (j > 0) {
      const struct alarm *p = &save.alarm[j - 1];
      int after = t.used && (!p->used || p->minute > t.minute);
      if (!after) break;
      save.alarm[j] = save.alarm[j - 1];
      j--;
    }
    save.alarm[j] = t;
  }
  STATS->alarm_count = alarm_count();
}
