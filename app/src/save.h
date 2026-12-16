/* halimj, 2026. GPL-3.0-or-later.
 * Settings and alarms on the card: /gbatime/GBATIME.SYS/SAVE0.DAT and
 * SAVE1.DAT, two copies of one image (gbamp3's and gbavideo's scheme): each
 * save writes the older copy with the next generation number and a
 * checksum over everything, so a power cut during a save leaves the other
 * copy whole; loading takes the newer valid copy. The time itself is not
 * saved (it is lost when the GBA is switched off; it is set at start).
 *
 * Image (little endian): "GBTSAVE1", u32 generation, 64 bytes of settings,
 * 10 alarms of 128 bytes, u32 FNV-1a of all bytes before it. */
#ifndef GBT_SAVE_H
#define GBT_SAVE_H
#include <stdint.h>

#define ROOT "/gbatime"
#define SAVE_DIR ROOT "/GBATIME.SYS"
#define MAX_ALARMS 10
#define SOUND_NAME 120          /* bytes of a sound's file name (in /gbatime), "" the built-in alarm */

enum { FMT_24H, FMT_12H };

struct settings {
  uint8_t time_format;       /* FMT_24H (default) / FMT_12H */
  uint8_t snooze;            /* index into snooze_minutes (default 1: 5 min; 6.3: 2 / 5 / 10) */
  int8_t correction;         /* clock correction, seconds per day (-60..60) */
  uint8_t count_h, count_m, count_s;   /* the countdown's last duration (default 5 min) */
  uint8_t lock_style;        /* LOCK_* (main.c), default 0: Light */
  uint8_t boost;             /* volume boost: 0 not set (+6 dB), else 1 + index into boost_gains (Off, +3, +6, +9 dB) */
  uint8_t info_size;         /* the countdown / stopwatch line on the clock: 0 Small (in the header), 1 Medium, 2 Big */
  uint8_t rtc;               /* 1 use the cart's real-time clock (default 0: Off; 6.0: On when found at the first start) */
  uint8_t clock_font;        /* 6.0: the big digits: 0 Inter, 1 SuperFW (enlarged; 6.1: the default) */
  uint8_t rtc_probed;        /* 6.0: 1 once the cart's clock was looked for (the first start) */
  uint8_t layout;            /* 0: saved before 6.0 (lock styles and sound names are moved on load), 1: 6.0, 2: 6.1, 3: 6.3 (snooze 2 / 5 / 10) */
  uint8_t seconds;           /* 6.1: the lock screens show the seconds (default 1) */
  uint8_t night;             /* 6.8: night mode (unlocked with SELECT held; START: day) */
  uint8_t reserved[49];
};

struct alarm {
  uint16_t minute;           /* minute of the day, 0..1439 */
  uint8_t used, on;
  uint8_t reserved[4];
  char sound[SOUND_NAME];    /* file name in /gbatime, "" the built-in alarm */
};

struct save_image {
  char magic[8];
  uint32_t generation;
  struct settings set;
  struct alarm alarm[MAX_ALARMS];
  char countdown_sound[SOUND_NAME];
  uint8_t reserved[8];
  uint32_t checksum;
};
_Static_assert(sizeof(struct settings) == 64, "save layout");
_Static_assert(sizeof(struct alarm) == 128, "save layout");
_Static_assert(sizeof(struct save_image) == 1488, "save layout");

extern struct save_image save;
extern const uint8_t snooze_minutes[3];

/* Loads the newer valid copy (defaults when there is none): the copy (0, 1) or -1. */
int save_load(void);
/* Writes the image to the older copy. 0 on success. */
int save_write(void);
/* Alarms in use, sorted by time (the order of the list on the clock screen). */
unsigned alarm_count(void);
void alarm_sort(void);
#endif
