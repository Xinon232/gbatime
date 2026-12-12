/* Halim Jarrar, 2026. GPL-3.0-or-later.
 * gbatime: an alarm clock for the Game Boy Advance, with alarm sounds
 * (.mp3, .gac) from the SD card (gbaSD: SuperCard SD, EZ-Flash Omega,
 * EverDrive GBA; FAT32 and exFAT).
 *
 * - At start the time is set (the GBA has no clock that keeps it: clock.h).
 * - Three views, L / R between them: Stopwatch, Clock, Countdown; B held
 *   1 s goes back to the clock. The countdown and the stopwatch run on in
 *   the background.
 * - Clock: the time, the next alarm and the alarms (up to 10, each on or
 *   off, every day). A: on / off (on "New alarm": a new one), A held 1 s:
 *   edit (time, on / off, sound, delete). START: import a sound from the
 *   card; SELECT: Settings.
 * - Ringing: A stops, B snoozes (Settings: 5, 9 or 10 min); unanswered,
 *   the alarm stops after 5 minutes and "Missed alarm" stays on screen.
 * - L + R locks (the screen stays on, dark, with the time; the keys do
 *   nothing) until START is held 1 s; an alarm still rings.
 * - Settings: Set time, Time format (18:56 / 6:56 pm), Snooze, Countdown
 *   sound, Clock correction (seconds a day), About. */
#include <stdint.h>
#include <string.h>
#include "alloc_hint.h"
#include "audio.h"
#include "browse.h"
#include "cart_io.h"
#include "clock.h"
#include "rtc.h"
#include "digits.h"
#include "exfat_repair.h"
#include "ezfo_driver.h"
#include "ff.h"
#include "font.h"
#include "hw.h"
#include "input.h"
#include "save.h"
#include "screen.h"
#include "sound.h"
#include "stats.h"
#include "ui.h"

#define VERSION "5.2"
#define HOLD 60u                  /* refreshes: a key held 1 s */
#define RING_MS (5u * 60000u)     /* an unanswered alarm rings this long */
#define REPEAT_FIRST 24u
#define REPEAT_NEXT 5u
#define C_DARK 0x0842             /* the lock screen */
#define C_DIM 0x2d6b

static FATFS fs;
static int card_ok;

/* ---- small things ---- */
/* To the next refresh; the alarm sound decodes meanwhile (sound_idle). */
static void frame(void) {
  scr_present();
  uint32_t v = vblank_count;
  while (vblank_count == v)
    if (!sound_idle()) halt();
}

static void stats_text(const char *t) {
  char *d = (char *)GBV_STATS_TEXT;
  unsigned i = 0;
  for (; t[i] && i < 255; i++) d[i] = t[i];
  d[i] = 0;
}

static char *fmt_2(char *o, unsigned v) {
  *o++ = (char)('0' + v / 10 % 10);
  *o++ = (char)('0' + v % 10);
  *o = 0;
  return o;
}

/* "18:56" or "6:56" (12 h; *pm set) */
static char *fmt_clock(char *o, unsigned minute, int *pm) {
  unsigned h = minute / 60 % 24, m = minute % 60;
  if (save.set.time_format == FMT_12H) {
    if (pm) *pm = h >= 12;
    h %= 12;
    if (!h) h = 12;
    o = fmt_u(o, h);
  } else {
    if (pm) *pm = 0;
    o = fmt_2(o, h);
  }
  *o++ = ':';
  return fmt_2(o, m);
}

/* "18:56" or "6:56 pm" */
static char *fmt_hm(char *o, unsigned minute) {
  int pm;
  o = fmt_clock(o, minute, &pm);
  if (save.set.time_format == FMT_12H) o = fmt_s(o, pm ? " pm" : " am");
  return o;
}

/* "1:05:09" / "5:09" */
static char *fmt_hms(char *o, uint32_t s) {
  if (s >= 3600) {
    o = fmt_u(o, s / 3600);
    *o++ = ':';
    o = fmt_2(o, s / 60 % 60);
  } else {
    o = fmt_u(o, s / 60);
  }
  *o++ = ':';
  return fmt_2(o, s % 60);
}

static unsigned now_minute(void) { return clock_tod_ms() / 60000u; }

static const char *clock_text(void) {
  static char t[16];
  fmt_hm(t, now_minute());
  return t;
}

/* ---- the big digits (digits.h) ---- */
static uint16_t mix(uint16_t fg, uint16_t bg, unsigned a) {
  unsigned r = ((fg & 31) * a + (bg & 31) * (15 - a) + 7) / 15;
  unsigned g = ((fg >> 5 & 31) * a + (bg >> 5 & 31) * (15 - a) + 7) / 15;
  unsigned b = ((fg >> 10 & 31) * a + (bg >> 10 & 31) * (15 - a) + 7) / 15;
  return (uint16_t)(r | g << 5 | b << 10);
}

static unsigned dig_of(char c) { return c == ':' ? 10 : (unsigned)(c - '0'); }

static int digits_width(const struct digit_font *f, const char *s) {
  int w = 0;
  for (; *s; s++) w += f->width[dig_of(*s)];
  return w;
}

/* The width of the first n characters. */
static int digits_prefix(const struct digit_font *f, const char *s, unsigned n) {
  int w = 0;
  for (unsigned i = 0; i < n && s[i]; i++) w += f->width[dig_of(s[i])];
  return w;
}

static void digits_draw(const struct digit_font *f, int x, int y, const char *s, uint16_t fg, uint16_t bg) {
  uint8_t pal[16];
  for (unsigned a = 0; a < 16; a++) pal[a] = (uint8_t)scr_color(mix(fg, bg, a));
  scr_dirty(y, y + (int)f->height);
  for (; *s; s++) {
    unsigned g = dig_of(*s), w = f->width[g], bpr = (w + 1) / 2;
    const uint8_t *d = f->data + f->offset[g];
    for (unsigned j = 0; j < f->height; j++) {
      int yy = y + (int)j;
      if (yy < 0 || yy >= 160) continue;
      uint8_t *p = scr + yy * 240;
      const uint8_t *row = d + j * bpr;
      for (unsigned i = 0; i < w; i++) {
        int xx = x + (int)i;
        if (xx < 0 || xx >= 240) continue;
        unsigned v = row[i >> 1];
        p[xx] = pal[(i & 1) ? v >> 4 : v & 15];
      }
    }
    x += (int)w;
  }
}

static void center_text(int y, const char *t, uint16_t fg) {
  txt_draw((240 - (int)txt_width(t)) / 2, y, 0, 240, t, 0, fg);
}
static void center_small(int y, const char *t, uint16_t fg) {
  small_draw((240 - (int)small_width(t)) / 2, y, t, fg);
}

/* ---- state ---- */
enum { VIEW_STOPWATCH, VIEW_CLOCK, VIEW_COUNTDOWN };
static unsigned view = VIEW_CLOCK;
static const char *const view_names[3] = {"Stopwatch", "Clock", "Countdown"};
/* stopwatch (running ms, clock.h) */
static int sw_run;
static int64_t sw_start, sw_acc;
static uint32_t sw_ms(void) { return (uint32_t)(sw_acc + (sw_run ? clock_run_ms() - sw_start : 0)); }
/* countdown */
enum { CD_IDLE, CD_RUN, CD_PAUSE };
static unsigned cd_state;
static int64_t cd_end;
static uint32_t cd_left;            /* paused: ms left */
static uint32_t cd_set_s(void) { return save.set.count_h * 3600u + save.set.count_m * 60u + save.set.count_s; }
static uint32_t cd_left_ms(void) {
  if (cd_state == CD_RUN) {
    int64_t l = cd_end - clock_run_ms();
    return l > 0 ? (uint32_t)l : 0;
  }
  return cd_state == CD_PAUSE ? cd_left : cd_set_s() * 1000u;
}
/* alarms */
static int64_t checked_min;          /* the last absolute minute checked */
static int64_t snooze_at = -1;       /* absolute ms of a snoozed alarm */
static unsigned snooze_minute;
static char snooze_sound[SOUND_NAME];
static int in_ring, previewing;

static void clock_was_set(void) { checked_min = clock_abs_ms() / 60000; snooze_at = -1; }

/* The next alarm that is on: minutes from now (1..1440), its minute in *m; 0: none. */
static unsigned next_alarm(unsigned *m) {
  unsigned now = now_minute(), best = 0;
  for (unsigned i = 0; i < MAX_ALARMS; i++) {
    const struct alarm *a = &save.alarm[i];
    if (!a->used || !a->on) continue;
    unsigned d = (a->minute + 1440u - now) % 1440u;
    if (!d) d = 1440;
    if (!best || d < best) { best = d; *m = a->minute; }
  }
  return best;
}

/* "Next alarm 7:00, in 8 h 12 min" / "Snoozed until 7:09" / "No alarm on" */
static void next_text(char *o) {
  if (snooze_at >= 0) {
    unsigned m = (unsigned)(snooze_at / 60000 % 1440);
    o = fmt_s(o, "Snoozed until ");
    fmt_hm(o, m);
    return;
  }
  unsigned m = 0, d = next_alarm(&m);
  if (!d) { fmt_s(o, "No alarm on"); return; }
  o = fmt_s(o, "Next alarm ");
  o = fmt_hm(o, m);
  o = fmt_s(o, ", in ");
  if (d >= 60) { o = fmt_u(o, d / 60); o = fmt_s(o, " h "); }
  o = fmt_u(o, d % 60);
  fmt_s(o, " min");
}

static void save_now(void) {
  if (card_ok) save_write();
}

/* ---- ringing ---- */
enum { RING_ALARM, RING_COUNTDOWN };
static int check_events(void);

/* Shown after an alarm rang out unanswered; A or B closes it (alarms still ring). */
static void missed(unsigned what, unsigned minute) {
  STATS->missed++;
  for (;;) {
    ui_begin();
    ui_header("gbatime", clock_text());
    ui_fill(0, ROW_Y, 240, 160 - ROW_Y, C_WHITE);
    center_text(40, what == RING_ALARM ? "Missed alarm" : "Countdown ended", C_BLACK);
    char t[48], *o = t;
    if (what == RING_ALARM) { o = fmt_s(o, "Alarm "); fmt_hm(o, minute); }
    else fmt_s(o, "Nobody stopped it.");
    center_text(64, t, C_GREY);
    center_small(140, "A: OK", C_GREY);
    STATS->screen = SCR_MISSED;
    stats_text(what == RING_ALARM ? "Missed alarm" : "Countdown ended");
    input_reset();
    int again = 0;
    while (!again) {
      frame();
      if (check_events()) { again = 1; continue; }
      if (input_frame() & (KEY_A | KEY_B)) return;
    }
  }
}

static void ring(unsigned what, unsigned minute, const char *sound) {
  volatile struct gbv_stats *s = STATS;
  in_ring = 1;
  previewing = 0;
  s->ring_kind = what + 1;
  s->ring_vbl = vblank_count;
  int64_t t0 = clock_run_ms();
  ui_begin();
  ui_fill(0, 0, 240, 160, C_WHITE);
  char t[48], *o = t;
  if (what == RING_ALARM) { o = fmt_s(o, "Alarm "); fmt_hm(o, minute); }
  else fmt_s(o, "Time is up");
  center_text(100, t, C_BLACK);
  center_small(146, what == RING_ALARM ? "A: Stop      B: Snooze" : "A: Stop", C_GREY);
  s->screen = SCR_RING;
  stats_text(t);
  scr_present();                    /* the screen first (shown at the next refresh), then the sound's first 0.25 s */
  s->ring_default = sound_start(sound) == SND_DEFAULT;
  input_reset();
  input_guard();
  unsigned shown = ~0u, flash = ~0u;
  int result = 0;                   /* 1 stop, 2 snooze, 3 missed */
  while (!result) {
    frame();
    sound_pump();
    uint32_t tod = clock_tod_ms();
    unsigned sec = tod / 60000u, f = (vblank_count / 30u) & 1;   /* (sec: the minute shown) */
    if (f != flash) {               /* the bar blinks */
      flash = f;
      ui_fill(0, 0, 240, 22, f ? C_BLUE : C_WHITE);
      center_text(3, what == RING_ALARM ? "Alarm" : "Countdown", C_BLACK);
    }
    if (sec != shown) {
      shown = sec;
      char c[16];
      int pm;
      fmt_clock(c, tod / 60000u, &pm);
      ui_fill(0, 30, 240, 60, C_WHITE);
      int w = digits_width(&digits_big, c), x = (240 - w) / 2;
      digits_draw(&digits_big, x, 36, c, C_BLACK, C_WHITE);
      if (save.set.time_format == FMT_12H) txt_draw(x + w + 4, 58, 0, 240, pm ? "pm" : "am", 0, C_GREY);
    }
    unsigned p = input_frame();
    if (p & KEY_A) result = 1;
    else if ((p & KEY_B) && what == RING_ALARM) result = 2;
    else if (clock_run_ms() - t0 >= RING_MS) result = 3;
  }
  sound_stop();
  if (result == 1) s->stops++;
  if (result == 2) {
    s->snoozes++;
    snooze_at = clock_abs_ms() + snooze_minutes[save.set.snooze] * 60000;
    snooze_minute = minute;
    strcpy(snooze_sound, sound);
  }
  s->ring_kind = 0;
  if (result == 3) missed(what, minute);
  in_ring = 0;
  input_reset();
  input_guard();
}

/* The alarms, a snoozed alarm and the countdown: rings when one is due (1: the screen was taken). */
static int check_events(void) {
  if (!clock_is_set || in_ring) return 0;
  if (cd_state == CD_RUN && clock_run_ms() >= cd_end) {
    cd_state = CD_IDLE;
    STATS->countdown_ends++;
    ring(RING_COUNTDOWN, 0, save.countdown_sound);
    return 1;
  }
  if (snooze_at >= 0 && clock_abs_ms() >= snooze_at) {
    snooze_at = -1;
    STATS->alarms_fired++;
    ring(RING_ALARM, snooze_minute, snooze_sound);
    return 1;
  }
  int64_t now = clock_abs_ms() / 60000;
  if (now <= checked_min) return 0;
  int64_t from = checked_min + 1;
  if (now - from >= 1440) from = now - 1439;
  checked_min = now;
  int fire = -1;
  for (int64_t m = from; m <= now; m++)
    for (unsigned i = 0; i < MAX_ALARMS; i++)
      if (save.alarm[i].used && save.alarm[i].on && save.alarm[i].minute == (unsigned)(m % 1440)) fire = (int)i;
  if (fire < 0) return 0;
  STATS->alarms_fired++;
  static char snd[SOUND_NAME];
  strcpy(snd, save.alarm[fire].sound);
  snooze_at = -1;                   /* a new alarm replaces a snoozed one */
  ring(RING_ALARM, save.alarm[fire].minute, snd);
  return 1;
}

static int app_tick(void) { return check_events(); }

/* ---- the time editor ---- */
/* Hours and minutes (12 h: and am / pm) of *minute; A: 1, B: 0 (no_cancel: B does nothing). */
static int time_edit(const char *title, const char *line, unsigned *minute, unsigned screen, int no_cancel) {
  unsigned h = *minute / 60 % 24, m = *minute % 60, field = 0;
  int twelve = save.set.time_format == FMT_12H, redraw = 1, dirty = 1;
  uint32_t rep[2] = {0, 0};
  for (;;) {
    if (redraw) {
      ui_begin();
      ui_header(title, clock_is_set ? 0 : "");
      ui_fill(0, ROW_Y, 240, 160 - ROW_Y, C_WHITE);
      if (line) center_text(22, line, C_GREY);
      center_small(132, "Up / Down: change   Left / Right: move", C_GREY);
      center_small(146, no_cancel ? "A: OK" : "A: OK      B: Cancel", C_GREY);
      STATS->screen = screen;
      input_reset();
      redraw = 0;
      dirty = 1;
    }
    if (dirty) {
      dirty = 0;
      char c[8];
      int pm;
      fmt_clock(c, h * 60 + m, &pm);
      unsigned hl = c[1] == ':' ? 1 : 2;
      const struct digit_font *f = &digits_big;
      int w = digits_width(f, c), extra = twelve ? 34 : 0, x = (240 - w - extra) / 2;
      ui_fill(0, 44, 240, 62, C_WHITE);
      digits_draw(f, x, 48, c, C_BLACK, C_WHITE);
      if (twelve) txt_draw(x + w + 6, 70, 0, 240, pm ? "pm" : "am", 0, C_BLACK);
      int fx, fw;
      if (field == 0) { fx = x; fw = digits_prefix(f, c, hl); }
      else if (field == 1) { fx = x + digits_prefix(f, c, hl + 1); fw = digits_prefix(f, c + hl + 1, 2); }
      else { fx = x + w + 4; fw = 22; }
      ui_fill(fx + 2, 48 + f->height + 4, fw - 4, 4, C_BLUE);
      STATS->sel = field;
      STATS->tod_ms = (h * 60 + m) * 60000u;
    }
    frame();
    if (app_tick()) { redraw = 1; continue; }
    unsigned p = input_frame(), held = input_held, nf = twelve ? 3 : 2;
    if (p & KEY_A) { *minute = h * 60 + m; return 1; }
    if ((p & KEY_B) && !no_cancel) return 0;
    if (p & KEY_LEFT) { field = (field + nf - 1) % nf; dirty = 1; }
    if (p & KEY_RIGHT) { field = (field + 1) % nf; dirty = 1; }
    for (unsigned j = 0; j < 2; j++) {
      unsigned key = j ? KEY_DOWN : KEY_UP;
      int step = 0;
      if (p & key) { step = 1; rep[j] = vblank_count + REPEAT_FIRST; }
      else if ((held & key) && (int32_t)(vblank_count - rep[j]) >= 0) { step = 1; rep[j] = vblank_count + REPEAT_NEXT; }
      if (!step) continue;
      unsigned up = !j;
      if (field == 0) h = up ? (h + 1) % 24 : (h + 23) % 24;
      else if (field == 1) m = up ? (m + 1) % 60 : (m + 59) % 60;
      else h = (h + 12) % 24;
      dirty = 1;
    }
  }
}

/* ---- 5.1: the cart's real-time clock (Secret Settings; Off by default) ---- */
/* Reads it and sets the clock from it: RTC_OK, RTC_NONE or RTC_NOT_SET. */
/* The SuperCard has no clock, and keeps its RAM copy of the ROM writable: the
 * clock's port (0x080000C4..C9) would be written into the app itself. */
static int rtc_allowed(void) { return cart_kind != CART_SUPERCARD; }
static int rtc_sync(void) {
  struct rtc_time t;
  int r = rtc_allowed() ? rtc_read(&t) : RTC_NONE;
  volatile struct gbv_stats *s = STATS;
  s->rtc_reads++;
  s->rtc_state = r == RTC_OK ? 1u : r == RTC_NOT_SET ? 3u : 2u;
  if (r != RTC_OK) return r;
  clock_set(((uint32_t)t.hour * 3600u + t.minute * 60u + t.second) * 1000u);
  clock_was_set();
  return RTC_OK;
}
/* 5.2: the date, for a cart clock that has none (never set, or its battery
 * ran out): day.month.year, 2000..2099. Up / Down change, Left / Right move,
 * A confirms (no cancel: the clock needs one). */
static unsigned month_days(unsigned y, unsigned m) {
  static const uint8_t n[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return m == 2 && y % 4 == 0 ? 29u : n[m - 1];      /* (2000..2099: every fourth year) */
}
static void date_edit(struct rtc_time *t) {
  unsigned field = 0;
  int redraw = 1, dirty = 1;
  uint32_t rep[2] = {0, 0};
  for (;;) {
    if (redraw) {
      ui_begin();
      ui_header("Set the date", "");
      ui_fill(0, ROW_Y, 240, 160 - ROW_Y, C_WHITE);
      center_text(22, "What is the date?", C_GREY);
      center_small(92, "day . month . year", C_GREY);
      center_small(106, "For the cart's clock (gbaplanner", C_GREY);
      center_small(116, "takes today's date from it too).", C_GREY);
      center_small(132, "Up / Down: change   Left / Right: move", C_GREY);
      center_small(146, "A: OK", C_GREY);
      STATS->screen = SCR_SETDATE;
      input_reset();
      redraw = 0;
      dirty = 1;
    }
    if (dirty) {
      dirty = 0;
      const struct digit_font *f = &digits_mid;
      char p[3][6];
      char *e = fmt_u(p[0], t->day);
      if (t->day < 10) { p[0][1] = p[0][0]; p[0][0] = '0'; e = p[0] + 2; }
      *e = 0;
      e = fmt_u(p[1], t->month);
      if (t->month < 10) { p[1][1] = p[1][0]; p[1][0] = '0'; e = p[1] + 2; }
      *e = 0;
      *fmt_u(p[2], t->year) = 0;
      const int gap = 12;
      int w[3], total = 2 * gap;
      for (int i = 0; i < 3; i++) total += w[i] = digits_width(f, p[i]);
      int x = (240 - total) / 2, y = 48;
      ui_fill(0, 44, 240, 44, C_WHITE);
      for (int i = 0; i < 3; i++) {
        digits_draw(f, x, y, p[i], C_BLACK, C_WHITE);
        if (i == (int)field) ui_fill(x + 2, y + f->height + 4, w[i] - 4, 4, C_BLUE);
        x += w[i];
        if (i < 2) ui_fill(x + gap / 2 - 2, y + f->height - 4, 4, 4, C_BLACK);
        x += gap;
      }
      STATS->sel = field;
    }
    frame();
    if (app_tick()) { redraw = 1; continue; }
    unsigned k = input_frame(), held = input_held;
    if (k & KEY_A) return;
    if (k & KEY_LEFT) { field = (field + 2) % 3; dirty = 1; }
    if (k & KEY_RIGHT) { field = (field + 1) % 3; dirty = 1; }
    for (unsigned j = 0; j < 2; j++) {
      unsigned key = j ? KEY_DOWN : KEY_UP;
      int step = 0;
      if (k & key) { step = 1; rep[j] = vblank_count + REPEAT_FIRST; }
      else if ((held & key) && (int32_t)(vblank_count - rep[j]) >= 0) { step = 1; rep[j] = vblank_count + REPEAT_NEXT; }
      if (!step) continue;
      int up = !j;
      if (field == 0) { unsigned n = month_days(t->year, t->month); t->day = (uint8_t)(up ? t->day % n + 1 : (t->day + n - 2) % n + 1); }
      else if (field == 1) t->month = (uint8_t)(up ? t->month % 12 + 1 : (t->month + 10) % 12 + 1);
      else t->year = (uint16_t)(up ? (t->year == 2099 ? 2000 : t->year + 1) : (t->year == 2000 ? 2099 : t->year - 1));
      if (t->day > month_days(t->year, t->month)) t->day = (uint8_t)month_days(t->year, t->month);
      dirty = 1;
    }
  }
}

/* The time just set goes to the cart's clock too. Its date stays; a clock
 * that has none (5.2) asks for the date first. */
static void rtc_store(void) {
  struct rtc_time t;
  if (!rtc_allowed()) return;
  int r = rtc_read(&t);
  if (r == RTC_NONE) return;                        /* (nothing answers: nothing to write to) */
  if (r != RTC_OK) {
    t = (struct rtc_time){2026, 1, 1, 0, 0, 0};
    date_edit(&t);
  }
  uint32_t tod = clock_tod_ms() / 1000u;
  t.hour = (uint8_t)(tod / 3600u);
  t.minute = (uint8_t)(tod / 60u % 60u);
  t.second = (uint8_t)(tod % 60u);
  if (!rtc_write(&t)) STATS->rtc_writes++;
}
static const char *rtc_problem(int r) {
  return r == RTC_NOT_SET ? "The cart's clock has not been\nset (or its battery is empty).\nSet the time and the date:\nthey are stored in the clock." :
                            "This cart has no real-time\nclock that answers. Turn it\nOff in Secret Settings, or\ncheck the cart's own RTC\nsetting.";
}

static void set_time(int first) {
  unsigned m = clock_is_set ? now_minute() : 12 * 60;
  if (!time_edit(first ? "Set the time" : "Set time", first ? "What time is it?" : 0, &m, SCR_SETTIME, first)) return;
  clock_set(m * 60000u);
  clock_was_set();
  if (save.set.rtc) rtc_store();
}

/* ---- the sound picker ---- */
static unsigned snd_files;
static const char *snd_cur;
static void sound_row(const struct list *l, unsigned i, struct row *o) {
  (void)l;
  if (i < SOUND_BUILTINS) {
    strcpy(o->text, sound_title(sound_builtin[i]));
    if (!strcmp(snd_cur, sound_builtin[i])) o->flags |= RF_CHECK;
    return;
  }
  i -= SOUND_BUILTINS;
  if (i >= snd_files) {
    strcpy(o->text, "Import sounds: START on the clock");
    o->flags |= RF_SUB;
    return;
  }
  const char *n = browse_name(i);
  strncpy(o->text, n, sizeof o->text - 1);
  if (!strcmp(n, snd_cur)) o->flags |= RF_CHECK;
}

/* name: SOUND_NAME bytes; A picks (1), B leaves it (0). START plays / stops a preview. */
static int pick_sound(const char *title, char *name) {
  snd_files = card_ok ? browse_scan(ROOT, BROWSE_FILES) : 0;
  snd_cur = name;
  struct list l = {.title = title, .count = snd_files + SOUND_BUILTINS + (snd_files == 0), .exits = KEY_A | KEY_B | KEY_START,
                   .screen = SCR_SOUND, .row = sound_row};
  l.sel = 0;
  for (unsigned b = 0; b < SOUND_BUILTINS; b++)
    if (!strcmp(name, sound_builtin[b])) l.sel = b;
  int f = name[0] && name[0] != '*' ? browse_find(name) : -1;
  if (f >= 0) l.sel = (unsigned)f + SOUND_BUILTINS;
  int r = 0;
  for (;;) {
    ui_begin();
    unsigned k = list_run(&l);
    const char *pick = l.sel < SOUND_BUILTINS ? sound_builtin[l.sel] : browse_name(l.sel - SOUND_BUILTINS);
    if (k == KEY_START || (k == KEY_A && !strcmp(pick, name))) {   /* START, or A on the sound already chosen: listen (again: stop) */
      if (previewing) { sound_stop(); previewing = 0; }
      else { sound_start(pick); previewing = 1; }
      continue;
    }
    if (k == KEY_A && strlen(pick) < SOUND_NAME) {    /* A on another sound: it is chosen (the tick moves); the list stays */
      if (previewing) { sound_stop(); previewing = 0; }
      strcpy(name, pick);
      r = 1;
      continue;
    }
    break;                                            /* B: back, with the sound chosen */
  }
  if (previewing) { sound_stop(); previewing = 0; }
  return r;
}

/* ---- an alarm's page ---- */
static struct alarm edit_a;
enum { AE_TIME, AE_ON, AE_SOUND, AE_DELETE, AE_COUNT };
static void alarm_row(const struct list *l, unsigned i, struct row *o) {
  (void)l;
  char *t = o->text;
  switch (i) {
  case AE_TIME: t = fmt_s(t, "Time: "); fmt_hm(t, edit_a.minute); break;
  case AE_ON: fmt_s(t, edit_a.on ? "Alarm: On" : "Alarm: Off"); break;
  case AE_SOUND: t = fmt_s(t, "Sound: "); strncpy(t, sound_title(edit_a.sound), 200); break;
  default: fmt_s(t, "Delete alarm"); o->flags |= RF_SEP; break;
  }
}

/* Edits alarm i (its slot); returns the slot it has after sorting, or -1 when deleted. */
static int alarm_page(unsigned i) {
  edit_a = save.alarm[i];
  struct list l = {.title = "Alarm", .count = AE_COUNT, .exits = KEY_A | KEY_B, .screen = SCR_ALARM, .row = alarm_row};
  int changed = 0, deleted = 0;
  for (;;) {
    ui_begin();
    unsigned k = list_run(&l);
    if (k != KEY_A) break;
    if (l.sel == AE_TIME) {
      unsigned m = edit_a.minute;
      if (time_edit("Alarm time", 0, &m, SCR_SETTIME, 0) && m != edit_a.minute) { edit_a.minute = (uint16_t)m; changed = 1; }
    } else if (l.sel == AE_ON) {
      edit_a.on ^= 1;
      changed = 1;
    } else if (l.sel == AE_SOUND) {
      char n[SOUND_NAME];
      strcpy(n, edit_a.sound);
      if (pick_sound("Alarm sound", n) && strcmp(n, edit_a.sound)) { strcpy(edit_a.sound, n); changed = 1; }
    } else {
      static const char *const opts[2] = {"Delete", "Keep"};
      if (ui_choose("Delete this alarm?", opts, 2, 1, SCR_CHOICE) == 0) { deleted = 1; break; }
    }
  }
  if (deleted) {
    memset(&save.alarm[i], 0, sizeof save.alarm[i]);
    alarm_sort();
    save_now();
    return -1;
  }
  if (!changed) return (int)i;
  save.alarm[i] = edit_a;
  save.alarm[i].reserved[0] = 0xA5;   /* (finds it after sorting; cleared below) */
  alarm_sort();
  int at = (int)i;
  for (unsigned j = 0; j < MAX_ALARMS; j++)
    if (save.alarm[j].reserved[0] == 0xA5) { save.alarm[j].reserved[0] = 0; at = (int)j; }
  save_now();
  return at;
}

/* ---- import ---- */
static char cur_dir[384] = "/";
static char sel_name[256];
static char src_path[640], dst_path[sizeof ROOT + 260];
static FIL fin, fout;
static uint8_t copy_buf[16384] __attribute__((aligned(4)));

static void import_row(const struct list *l, unsigned i, struct row *o) {
  (void)l;
  strncpy(o->text, browse_name(i), sizeof o->text - 1);
  if (browse_is_dir(i)) { o->flags |= RF_FOLDER; return; }
  uint64_t b = browse_size(i);
  char *r = o->right;
  if (b >= 1024u * 1024u) { r = fmt_dec2(r, b * 10 / (1024u * 1024u), 10); fmt_s(r, " MB"); }
  else { r = fmt_u(r, (uint32_t)(b / 1024u)); fmt_s(r, " KB"); }
}

static void wait_ok(const char *title, const char *text) {
  for (;;) {
    ui_message(title, text);
    stats_text(text);
    input_reset();
    for (;;) {
      frame();
      if (app_tick()) break;
      if (input_frame() & (KEY_A | KEY_B)) return;
    }
  }
}

static void copy_screen(const char *name, uint64_t done, uint64_t total) {
  ui_fill(20, 90, 200, 10, C_LIGHT);
  unsigned w = total ? (unsigned)(done * 200 / total) : 200;
  ui_fill(20, 90, (int)w, 10, C_BLUE);
  (void)name;
}

/* Copies browse entry i into /gbatime; 0, or an error code. */
static int import_file(unsigned i) {
  volatile struct gbv_stats *s = STATS;
  const char *name = browse_name(i);
  if (strlen(name) >= SOUND_NAME) return 100;
  strcpy(src_path, cur_dir);
  if (strcmp(cur_dir, "/")) strcat(src_path, "/");
  strcat(src_path, name);
  strcpy(dst_path, ROOT "/");
  strcat(dst_path, name);
  static char nm[SOUND_NAME];
  strcpy(nm, name);
  uint64_t total = browse_size(i), done = 0;
  f_mkdir(ROOT);
  static FILINFO fi;
  if (f_stat(dst_path, &fi) == FR_OK) {
    static const char *const opts[2] = {"Replace it", "Cancel"};
    if (ui_choose("It is in gbatime already", opts, 2, 1, SCR_CHOICE) != 0) return -1;
  }
  ui_begin();
  ui_header("Importing", 0);
  ui_fill(0, ROW_Y, 240, 160 - ROW_Y, C_WHITE);
  txt_draw(10, 50, 10, 230, nm, 0, C_BLACK);
  s->screen = SCR_COPY;
  if (f_open(&fin, src_path, FA_READ) != FR_OK) return 1;
  if (f_open(&fout, dst_path, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) { f_close(&fin); return 2; }
  int e = 0;
  copy_screen(nm, 0, total);
  for (;;) {
    UINT got = 0, put = 0;
    if (f_read(&fin, copy_buf, sizeof copy_buf, &got) != FR_OK) { e = 3; break; }
    if (!got) break;
    if (f_write(&fout, copy_buf, got, &put) != FR_OK || put != got) { e = 4; break; }
    done += got;
    s->copy_bytes = (uint32_t)done;
    copy_screen(nm, done, total);
    if (check_events()) {           /* an alarm rang meanwhile */
      ui_begin();
      ui_header("Importing", 0);
      ui_fill(0, ROW_Y, 240, 160 - ROW_Y, C_WHITE);
      txt_draw(10, 50, 10, 230, nm, 0, C_BLACK);
      s->screen = SCR_COPY;
    }
  }
  f_close(&fin);
  if (f_close(&fout) != FR_OK && !e) e = 5;
  if (e) { f_unlink(dst_path); s->imports_failed++; return e; }
  s->imports_ok++;
  return 0;
}

static void import_screen(void) {
  if (!card_ok) { wait_ok("Import", "There is no SD card."); return; }
  struct list l = {.exits = KEY_A | KEY_B, .screen = SCR_IMPORT, .row = import_row,
                   .empty = "No .mp3 or .gac files\nin this folder."};
  int rescan = 1;
  for (;;) {
    if (rescan) {
      l.count = browse_scan(cur_dir, BROWSE_SOUNDS);
      int f = sel_name[0] ? browse_find(sel_name) : -1;
      l.sel = f >= 0 ? (unsigned)f : 0;
      l.top = 0;
      rescan = 0;
    }
    l.title = !strcmp(cur_dir, "/") ? "Import a sound" : strrchr(cur_dir, '/') + 1;
    ui_begin();
    unsigned k = list_run(&l);
    if (k == KEY_B) {
      if (!strcmp(cur_dir, "/")) return;
      char *slash = strrchr(cur_dir, '/');
      strcpy(sel_name, slash + 1);
      if (slash == cur_dir) slash[1] = 0;
      else *slash = 0;
      rescan = 1;
      continue;
    }
    if (!l.count) continue;
    const char *n = browse_name(l.sel);
    if (browse_is_dir(l.sel)) {
      if (strlen(cur_dir) + strlen(n) + 2 <= sizeof cur_dir) {
        if (strcmp(cur_dir, "/")) strcat(cur_dir, "/");
        strcat(cur_dir, n);
        sel_name[0] = 0;
        rescan = 1;
      }
      continue;
    }
    strcpy(sel_name, n);
    if (!strcmp(cur_dir, ROOT)) { wait_ok("Import", "This sound is in the\nfolder gbatime already."); continue; }
    int e = import_file(l.sel);
    static char t[200];
    if (e < 0) continue;
    if (e == 100) { wait_ok("Import", "The file name is too long."); continue; }
    if (e) {
      char *o = fmt_s(t, "Could not import it\n(error ");
      o = fmt_u(o, (uint32_t)e);
      fmt_s(o, ").");
      wait_ok("Import", t);
      rescan = 1;
      continue;
    }
    char *o = fmt_s(t, "Imported:\n");
    unsigned nl = strlen(sel_name);
    if (nl > 30) { memcpy(o, sel_name, 27); o = fmt_s(o + 27, "..."); }
    else o = fmt_s(o, sel_name);
    fmt_s(o, "\n\nPick it for an alarm:\nhold A on the alarm.");
    wait_ok("Import", t);
    rescan = 1;
  }
}

/* The lock screen's designs (Settings: Lock screen). */
enum { LOCK_LIGHT, LOCK_DARK, LOCK_ANALOG_LIGHT, LOCK_ANALOG, LOCK_BIG_LIGHT, LOCK_DRIFT, LOCK_INFO, LOCK_NIGHT, LOCK_SUNRISE, LOCK_STYLES };
/* (pairs in light and dark are named alike) */
static const char *const lock_names[LOCK_STYLES] = {"Clock light", "Clock dark", "Analog clock light", "Analog clock dark", "Big clock",
                                                    "Drifting clock", "Info panel", "Night (dim red)", "Sunrise (wake-up light)"};
static const char *const lock_short[LOCK_STYLES] = {"Clock light", "Clock dark", "Analog light", "Analog dark", "Big clock",
                                                    "Drifting", "Info panel", "Night", "Sunrise"};

/* ---- settings ---- */
enum { SET_TIME, SET_FORMAT, SET_SNOOZE, SET_VOLUME, SET_CDSOUND, SET_LOCK, SET_INFO, SET_CORR, SET_ABOUT, SET_COUNT };
static const char *const info_names[3] = {"Small", "Medium", "Big"};
/* Volume boost: 1 + level in the save (0: not set, +6 dB) */
static unsigned boost_level(void) { return save.set.boost >= 1 && save.set.boost <= 4 ? save.set.boost - 1u : 2u; }
static const char *const boost_names[4] = {"Off", "+3 dB", "+6 dB", "+9 dB"};
static void settings_row(const struct list *l, unsigned i, struct row *o) {
  (void)l;
  char *t = o->text;
  switch (i) {
  case SET_TIME: fmt_s(t, "Set time"); fmt_hm(o->right, now_minute()); break;
  case SET_FORMAT: fmt_s(t, save.set.time_format == FMT_12H ? "Time format: 6:56 pm" : "Time format: 18:56"); break;
  case SET_SNOOZE: t = fmt_s(t, "Snooze: "); t = fmt_u(t, snooze_minutes[save.set.snooze]); fmt_s(t, " min"); break;
  case SET_VOLUME: t = fmt_s(t, "Volume boost: "); fmt_s(t, boost_names[boost_level()]); break;
  case SET_CDSOUND: t = fmt_s(t, "Countdown sound: "); strncpy(t, sound_title(save.countdown_sound), 200); break;
  case SET_LOCK: t = fmt_s(t, "Lock screen: "); fmt_s(t, lock_short[save.set.lock_style < LOCK_STYLES ? save.set.lock_style : 0]); break;
  case SET_INFO: t = fmt_s(t, "Timer text size: "); fmt_s(t, info_names[save.set.info_size < 3 ? save.set.info_size : 0]); break;
  case SET_CORR: {
    int c = save.set.correction;
    t = fmt_s(t, "Clock correction: ");
    if (c > 0) *t++ = '+';
    if (c < 0) { *t++ = '-'; c = -c; }
    t = fmt_u(t, (uint32_t)c);
    fmt_s(t, " s a day");
    break;
  }
  default: fmt_s(t, "About"); o->flags |= RF_SEP; break;
  }
}

static const char *const about_titles[5] = {"About", "Controls", "Controls", "Sounds and the card", "Secret Settings"};
static const char *const about_lines[5][9] = {
    {"gbatime " VERSION, "An alarm clock for the GBA.", "Halim Jarrar, 2026. GPL-3.0.", "#The digits: Inter (SIL OFL 1.1).", "#Built-in sounds: CC0 (manual).",
     "#MP3: Helix (RealNetworks RPSL).", "#SD card: gbaSD and FatFs.", "#Fonts: SuperFW, 5x7.", "#Keep the GBA switched on."},
    {"#Clock", "A: alarm on / off", "Hold A 1 s: edit alarm", "START: import, SELECT: settings", "L / R: stopwatch, countdown",
     "#Everywhere", "Hold B 1 s: back to the clock", "L + R: lock", "Hold START 1 s: unlock"},
    {"#Ringing", "A: stop", "B: snooze", "#Stopwatch", "A: start / stop, B: reset", "#Countdown", "Up / Down, Left / Right: set",
     "A: start / pause, B: reset", ""},
    {"#Sounds", "Put .mp3 or .gac files on the", "card. START on the clock copies", "one into the folder gbatime.",
     "#The time", "The GBA forgets the time when it", "is switched off: set it at start.", "A fast or slow GBA: Clock", "correction in Settings."},
    {"Press A to open", "Secret Settings.", "#Real-time clock", "For carts with a clock (not", "all flashcarts have one): the", "time is read at start.", "", "", ""},
};

/* Secret Settings (A on the last About page): Real-time clock Off / On. */
static void secret_row(const struct list *l, unsigned i, struct row *o) {
  (void)l; (void)i;
  fmt_s(o->text, save.set.rtc ? "Real-time clock: On" : "Real-time clock: Off");
}
static void secret_screen(void) {
  struct list l = {.title = "Secret Settings", .count = 1, .exits = KEY_A | KEY_B | KEY_SELECT, .screen = SCR_SECRET, .row = secret_row};
  for (;;) {
    ui_begin();
    if (list_run(&l) != KEY_A) return;
    save.set.rtc ^= 1;
    save_now();
    if (save.set.rtc) {                               /* the clock now: found, or why not */
      int r = rtc_sync();
      if (r == RTC_OK) {
        static char t[80];
        char *o = fmt_s(t, "Clock found. The time is\nnow taken from it: ");
        fmt_hm(o, now_minute());
        wait_ok("Real-time clock", t);
      } else {
        wait_ok("Real-time clock", rtc_problem(r));
        if (r == RTC_NOT_SET) set_time(0);            /* 5.2: then the time and the date go to the clock */
      }
    }
  }
}

static void settings_screen(void) {
  struct list l = {.title = "Settings", .count = SET_COUNT, .exits = KEY_A | KEY_B | KEY_SELECT | KEY_LEFT | KEY_RIGHT,
                   .screen = SCR_SETTINGS, .row = settings_row};
  for (;;) {
    ui_begin();
    unsigned k = list_run(&l);
    if (k == KEY_LEFT || k == KEY_RIGHT) {
      if (l.sel == SET_VOLUME) {                      /* changed right on the row: Left / Right */
        unsigned v = (boost_level() + (k == KEY_RIGHT ? 1u : 3u)) % 4u;
        save.set.boost = (uint8_t)(v + 1);
        sound_boost(v);
        save_now();
      }
      continue;
    }
    if (k != KEY_A) return;
    switch (l.sel) {
    case SET_VOLUME: {                                 /* A: the next level (Off after +9) */
      unsigned v = (boost_level() + 1u) % 4u;
      save.set.boost = (uint8_t)(v + 1);
      sound_boost(v);
      save_now();
      break;
    }
    case SET_TIME: set_time(0); break;
    case SET_FORMAT: {
      static const char *const opts[2] = {"18:56", "6:56 pm"};
      int c = ui_choose("Time format", opts, 2, save.set.time_format, SCR_CHOICE);
      if (c >= 0 && (unsigned)c != save.set.time_format) { save.set.time_format = (uint8_t)c; save_now(); }
      break;
    }
    case SET_SNOOZE: {
      static const char *const opts[3] = {"5 min", "9 min", "10 min"};
      int c = ui_choose("Snooze", opts, 3, save.set.snooze, SCR_CHOICE);
      if (c >= 0 && (unsigned)c != save.set.snooze) { save.set.snooze = (uint8_t)c; save_now(); }
      break;
    }
    case SET_CDSOUND: {
      char n[SOUND_NAME];
      strcpy(n, save.countdown_sound);
      if (pick_sound("Countdown sound", n) && strcmp(n, save.countdown_sound)) { strcpy(save.countdown_sound, n); save_now(); }
      break;
    }
    case SET_LOCK: {
      int c = ui_choose("Lock screen", lock_names, LOCK_STYLES, save.set.lock_style < LOCK_STYLES ? save.set.lock_style : 0, SCR_CHOICE);
      if (c >= 0 && (unsigned)c != save.set.lock_style) { save.set.lock_style = (uint8_t)c; save_now(); }
      break;
    }
    case SET_INFO: {
      int c = ui_choose("Timer text size", info_names, 3, save.set.info_size < 3 ? save.set.info_size : 0, SCR_CHOICE);
      if (c >= 0 && (unsigned)c != save.set.info_size) { save.set.info_size = (uint8_t)c; save_now(); }
      break;
    }
    case SET_CORR: {
      static char texts[121][16];
      static const char *opts[121];
      for (int i = 0; i < 121; i++) {
        int c = i - 60;
        char *t = texts[i];
        if (c > 0) *t++ = '+';
        if (c < 0) { *t++ = '-'; c = -c; }
        t = fmt_u(t, (uint32_t)c);
        fmt_s(t, " s a day");
        opts[i] = texts[i];
      }
      int c = ui_choose("Clock correction", opts, 121, (unsigned)(save.set.correction + 60), SCR_CHOICE);
      if (c >= 0 && c - 60 != save.set.correction) {
        save.set.correction = (int8_t)(c - 60);
        clock_correction(save.set.correction);
        save_now();
      }
      break;
    }
    default: if (ui_pages(about_titles, about_lines, 5, SCR_ABOUT)) secret_screen(); break;
    }
  }
}

/* ---- the three views ---- */
static unsigned main_sel, main_top;     /* the clock's list: 0 "New alarm", 1.. the alarms */
#define LIST_Y 80
#define LIST_ROWS 4

static void footer(void) {
  ui_fill(0, 145, 240, 15, C_WHITE);
  ui_fill(0, 144, 240, 1, C_GREY);
  int x = 0, w[3], total = 0;
  for (unsigned i = 0; i < 3; i++) total += w[i] = (int)small_width(view_names[i]);
  int gap = (240 - total) / 4;
  x = gap;
  for (unsigned i = 0; i < 3; i++) {
    if (i == view) ui_fill(x - 4, 146, w[i] + 8, 12, C_BLUE);
    small_draw(x, 148, view_names[i], i == view ? C_BLACK : C_GREY);
    x += w[i] + gap;
  }
}

/* The sound's name between the time and the switch (x 200): right-aligned,
 * cut with "..." when it is longer. */
#define SND_X0 76
#define SND_X1 192
static void small_fit(const char *s, int w, char *out) {
  if (strlen(s) < SOUND_NAME && (int)small_width(s) <= w) { strcpy(out, s); return; }
  const char *p = s, *last = s;
  char buf[SOUND_NAME + 4];
  for (;;) {                                       /* whole characters (UTF-8) while they fit with "..." */
    const char *q = p;
    if (!*q) break;
    utf8_next(&q);
    size_t k = (size_t)(q - s);
    if (k > SOUND_NAME - 1) break;
    memcpy(buf, s, k);
    strcpy(buf + k, "...");
    if ((int)small_width(buf) > w) break;
    last = p = q;
  }
  size_t k = (size_t)(last - s);
  while (k && s[k - 1] == ' ') k--;               /* (no space before the dots) */
  memcpy(out, s, k);
  strcpy(out + k, "...");
}

static void draw_alarm_row(unsigned i) {
  if (i < main_top || i >= main_top + LIST_ROWS) return;
  int y = LIST_Y + (int)(i - main_top) * ROW_H;
  unsigned n = alarm_count();
  uint16_t bg = i == main_sel ? C_BLUE : C_WHITE;
  ui_fill(0, y, 240, ROW_H, bg);
  if (i > n) return;
  if (i == 0) {
    txt_draw_bg(6, y, 6, 234, n < MAX_ALARMS ? "+ New alarm" : "+ New alarm (10 at most)", 0, n < MAX_ALARMS ? C_BLACK : C_LIGHT, bg);
    return;
  }
  const struct alarm *a = &save.alarm[i - 1];
  char t[16];
  fmt_hm(t, a->minute);
  txt_draw_bg(6, y, 6, 120, t, 0, a->on ? C_BLACK : C_GREY, bg);
  char snd[SOUND_NAME + 4], nm[SOUND_NAME + 4];
  strcpy(nm, sound_title(a->sound));
  if (a->sound[0] == '*') {                        /* (the built-in music: without " (music)" here) */
    size_t n = strlen(nm);
    if (n > 8 && !strcmp(nm + n - 8, " (music)")) nm[n - 8] = 0;
  }
  small_fit(nm, SND_X1 - SND_X0, snd);
  small_draw(SND_X1 - (int)small_width(snd), y + 5, snd, C_GREY);
  /* a switch: on (blue, right) / off (grey, left) */
  ui_fill(200, y + 4, 28, 9, a->on ? 0x5e88 : C_LIGHT);
  ui_fill(a->on ? 219 : 201, y + 5, 8, 7, C_WHITE);
}

static void draw_list(void) {
  unsigned n = alarm_count();
  if (main_sel > n) main_sel = n;
  if (main_sel < main_top) main_top = main_sel;
  if (main_sel >= main_top + LIST_ROWS) main_top = main_sel - LIST_ROWS + 1;
  for (unsigned r = 0; r < LIST_ROWS; r++) {
    unsigned i = main_top + r;
    if (i > n) ui_fill(0, LIST_Y + (int)r * ROW_H, 240, ROW_H, C_WHITE);
    else draw_alarm_row(i);
  }
  STATS->sel = main_sel;
  STATS->count = n + 1;
}

/* The next alarm and the countdown / stopwatch lines in the size from
 * Settings (Timer text size), a size smaller where a line would not fit. */
static int timer_shown(void) { return cd_state != CD_IDLE || sw_run; }
static unsigned info_font(void) { return save.set.info_size <= FONT_BIG ? save.set.info_size : FONT_SMALL; }
static unsigned info_fit(const char *s, int w) {
  unsigned f = info_font();
  while (f > FONT_SMALL && (int)line_width(f, s) > w) f--;
  return f;
}
static int info_y(int y_small) {               /* (the line's top for the same middle as the small font's) */
  unsigned f = info_font();
  return f == FONT_BIG ? y_small - 4 : f == FONT_MEDIUM ? y_small - 2 : y_small;
}
static void info_center(int y, const char *s, uint16_t c) {
  unsigned f = info_fit(s, 236);
  font_draw(f, (240 - (int)line_width(f, s)) / 2, y, s, c);
}
static uint16_t info_color(uint16_t dim, uint16_t fg) { return info_font() == FONT_SMALL ? dim : fg; }

static void draw_header(void) {
  char r[32] = "";
  if (view == VIEW_CLOCK) {
    if (cd_state != CD_IDLE) { char *o = fmt_s(r, cd_state == CD_RUN ? "Countdown " : "Paused "); fmt_hms(o, (cd_left_ms() + 999) / 1000); }
    else if (sw_run) { char *o = fmt_s(r, "Stopwatch "); fmt_hms(o, sw_ms() / 1000); }
    unsigned f = save.set.info_size;
    if (r[0] && (f == FONT_MEDIUM || f == FONT_BIG)) {   /* Medium / Big: the line in place of the title */
      ui_header("", "");
      font_draw(f, (240 - (int)line_width(f, r)) / 2, f == FONT_BIG ? 0 : 2, r, C_BLACK);
    } else {
      ui_header("gbatime", r);
    }
  } else {
    ui_header(view_names[view], 0);
  }
}

/* The clock's time (each second) */
static uint32_t shown_s = ~0u, shown_min = ~0u;
static void draw_clock(int force) {
  uint32_t tod = clock_tod_ms(), sec = tod / 1000u;
  if (!force && sec == shown_s) return;
  shown_s = sec;
  char c[8], ss[4];
  int pm;
  fmt_clock(c, tod / 60000u, &pm);
  fmt_2(ss, sec % 60);
  int w = digits_width(&digits_big, c), x = (240 - w - 26) / 2;
  if (force || tod / 60000u != shown_min) {
    ui_fill(0, ROW_Y, 240, 50, C_WHITE);
    digits_draw(&digits_big, x, 20, c, C_BLACK, C_WHITE);
    if (save.set.time_format == FMT_12H) txt_draw(x + w + 5, 44, 0, 240, pm ? "pm" : "am", 0, C_GREY);
    char t[64];
    next_text(t);
    ui_fill(0, 63, 240, 16, C_WHITE);
    info_center(info_y(67), t, info_color(C_GREY, C_BLACK));
    ui_fill(0, LIST_Y - 1, 240, 1, C_GREY);
    shown_min = tod / 60000u;
  }
  ui_fill(x + w + 5, 22, 22, 16, C_WHITE);
  txt_draw(x + w + 5, 22, 0, 240, ss, 0, C_GREY);
}

static void draw_stopwatch(int force) {
  static uint32_t shown = ~0u, shown_sec = ~0u;
  static int x0, w0;
  uint32_t ms = sw_ms(), cs = ms / 10;
  if (!force && cs == shown) return;
  shown = cs;
  char c[16], f[4] = {'.', 0, 0, 0};
  fmt_2(f + 1, cs % 100);
  if (force || ms / 1000 != shown_sec) {
    shown_sec = ms / 1000;
    fmt_hms(c, ms / 1000);
    w0 = digits_width(&digits_big, c);
    x0 = (240 - w0 - 28) / 2;
    ui_fill(0, 30, 240, 46, C_WHITE);
    digits_draw(&digits_big, x0, 34, c, sw_run || !ms ? C_BLACK : C_GREY, C_WHITE);
  }
  ui_fill(x0 + w0 + 2, 58, 28, 16, C_WHITE);
  txt_draw(x0 + w0 + 2, 58, 0, 240, f, 0, C_GREY);
}

static unsigned cd_field;           /* 0 h, 1 m, 2 s (while not running) */
static void draw_countdown(int force) {
  static uint32_t shown = ~0u;
  uint32_t left = (cd_left_ms() + 999) / 1000;
  if (!force && left == shown) return;
  shown = left;
  char c[16], *o = c;
  o = fmt_u(o, left / 3600);
  *o++ = ':';
  o = fmt_2(o, left / 60 % 60);
  *o++ = ':';
  fmt_2(o, left % 60);
  const struct digit_font *f = &digits_big;
  int w = digits_width(f, c);
  if (w > 236) { f = &digits_mid; w = digits_width(f, c); }
  int x = (240 - w) / 2;
  ui_fill(0, 26, 240, 56, C_WHITE);
  digits_draw(f, x, 30, c, cd_state == CD_RUN ? C_BLACK : cd_state == CD_PAUSE ? C_GREY : C_BLACK, C_WHITE);
  if (cd_state == CD_IDLE) {      /* the field being set */
    unsigned hl = left / 3600 >= 10 ? 2 : 1, at = cd_field == 0 ? 0 : cd_field == 1 ? hl + 1 : hl + 4;
    int fx = x + digits_prefix(f, c, at), fw = digits_prefix(f, c + at, cd_field == 0 ? hl : 2);
    ui_fill(fx + 2, 30 + f->height + 4, fw - 4, 4, C_BLUE);
  }
  STATS->countdown_ms = cd_left_ms();
  STATS->sel = cd_field;
}

static const char *view_hint(void) {
  switch (view) {
  case VIEW_STOPWATCH: return sw_run ? "A: stop" : sw_ms() ? "A: go on      B: reset" : "A: start";
  case VIEW_COUNTDOWN:
    return cd_state == CD_RUN ? "A: pause      B: reset" : cd_state == CD_PAUSE ? "A: go on      B: reset" : "Up / Down: set      A: start";
  default: return "";
  }
}

static void draw_view(void) {
  ui_begin();
  ui_fill(0, 0, 240, 160, C_WHITE);
  draw_header();
  if (view == VIEW_CLOCK) {
    shown_min = ~0u;
    draw_clock(1);
    draw_list();
    STATS->screen = SCR_CLOCK;
  } else {
    if (view == VIEW_STOPWATCH) draw_stopwatch(1);
    else draw_countdown(1);
    ui_fill(0, 110, 240, 20, C_WHITE);
    center_small(118, view_hint(), C_GREY);
    STATS->screen = view == VIEW_STOPWATCH ? SCR_STOPWATCH : SCR_COUNTDOWN;
  }
  footer();
  STATS->main_view = view;
}

static void hint_again(void) {
  ui_fill(0, 110, 240, 20, C_WHITE);
  center_small(118, view_hint(), C_GREY);
}

/* ---- lock ---- */
#define LOCK_HINT "Locked: hold START to unlock"
#define RGB(r, g, b) ((uint16_t)((r) | (g) << 5 | (b) << 10))
#define C_ORANGE RGB(31, 15, 0)

struct lock_look { uint16_t bg, fg, dim; };
static const struct lock_look look_dark = {C_DARK, 0x6318, C_DIM}, look_night = {C_BLACK, RGB(13, 0, 0), RGB(10, 0, 0)},
                              look_light = {C_WHITE, C_BLACK, C_GREY};

/* ms until the next ring (a snooze or the next alarm that is on); -1: none */
static int64_t next_ring_ms(void) {
  if (snooze_at >= 0) return snooze_at - clock_abs_ms();
  unsigned m = 0, d = next_alarm(&m);
  if (!d) return -1;
  return (int64_t)d * 60000 - clock_tod_ms() % 60000u;
}

/* Sunrise: dark until 30 min before the next ring, then through red and
 * orange to a warm light; the digits turn dark once the light is bright. */
#define SUNRISE_MS (30 * 60000)
static unsigned sunrise_step(void) {             /* 0 (dark) .. 32 (the ring) */
  int64_t t = next_ring_ms();
  if (t < 0 || t >= SUNRISE_MS) return 0;
  return (unsigned)(32 - t * 32 / SUNRISE_MS);
}
static unsigned lerp(unsigned a, unsigned b, unsigned k, unsigned n) { return (a * (n - k) + b * k) / n; }
static struct lock_look sunrise_look(unsigned k) {
  static const uint8_t key[3][3] = {{2, 2, 2}, {20, 5, 2}, {31, 25, 14}};   /* dark, red, warm light */
  unsigned a = k < 16 ? 0 : 1, kk = k < 16 ? k : k - 16;
  if (k >= 32) a = 1, kk = 16;
  uint16_t bg = RGB(lerp(key[a][0], key[a + 1][0], kk, 16), lerp(key[a][1], key[a + 1][1], kk, 16), lerp(key[a][2], key[a + 1][2], kk, 16));
  struct lock_look l = {bg, 0x6318, C_DIM};
  if (k >= 20) { l.fg = RGB(8, 3, 1); l.dim = RGB(12, 6, 2); }
  else if (k >= 8) { l.fg = RGB(31, 24, 18); l.dim = RGB(24, 14, 10); }
  return l;
}

/* The lines under the time: the next alarm, a countdown (else a running stopwatch). */
static void lock_lines(char *next, char *cd) {
  next_text(next);
  cd[0] = 0;
  if (cd_state != CD_IDLE) {
    char *o = fmt_s(cd, cd_state == CD_RUN ? "Countdown " : "Countdown paused ");
    fmt_hms(o, (cd_left_ms() + 999) / 1000);
  } else if (sw_run) {
    char *o = fmt_s(cd, "Stopwatch ");
    fmt_hms(o, sw_ms() / 1000);
  }
}


/* Dark, Night, Light, Sunrise, Drifting: the time and two lines, at an offset. */
static void lock_classic(const struct lock_look *k, int dx, int dy, int hint) {
  char c[8], t[64], u[64];
  int pm;
  uint32_t tod = clock_tod_ms();
  fmt_clock(c, tod / 60000u, &pm);
  lock_lines(t, u);
  int w = digits_width(&digits_big, c), x = (240 - w) / 2 + dx;
  ui_fill(0, 0, 240, hint ? 140 : 160, k->bg);
  digits_draw(&digits_big, x, 36 + dy, c, k->fg, k->bg);
  if (save.set.time_format == FMT_12H) small_draw(x + w + 4, 68 + dy, pm ? "pm" : "am", k->dim);
  int gap = info_font() == FONT_BIG ? 17 : info_font() == FONT_MEDIUM ? 14 : 13;
  unsigned f = info_fit(t, 236);
  font_draw(f, (240 - (int)line_width(f, t)) / 2 + dx, 96 + dy, t, info_color(k->dim, k->fg));
  if (u[0]) { f = info_fit(u, 236); font_draw(f, (240 - (int)line_width(f, u)) / 2 + dx, 96 + gap + dy, u, info_color(k->dim, k->fg)); }
}

/* Drifting: a new place every minute, so no pixel shows the same all night. */
static void drift_offset(unsigned minute, int *dx, int *dy) {
  uint32_t h = minute * 2654435761u;
  h ^= h >> 15;
  *dx = (int)(h % 41u) - 20;              /* the block is up to 200 px wide */
  *dy = (int)(h / 41u % 61u) - 32;        /* 36..118 moves within 4..146 */
}

/* Big clock: the hours above the minutes, as large as the screen allows. */
static void lock_big(const struct lock_look *k, int full) {
  char c[8], hh[4], mm[4], t[64], u[64];
  int pm;
  fmt_clock(c, clock_tod_ms() / 60000u, &pm);
  char *colon = strchr(c, ':');
  unsigned n = (unsigned)(colon - c);
  memcpy(hh, c, n);
  hh[n] = 0;
  strcpy(mm, colon + 1);
  int r = 12 + 2 * digits_huge.width[0];          /* right of the digits */
  int x = r + 12;
  if (full) {
    ui_fill(0, 0, 240, 160, k->bg);
    digits_draw(&digits_huge, r - digits_width(&digits_huge, hh), 4, hh, k->fg, k->bg);
    digits_draw(&digits_huge, 12, 83, mm, k->fg, k->bg);
  } else {
    ui_fill(x, 0, 240 - x, 160, k->bg);
  }
  if (save.set.time_format == FMT_12H) txt_draw(x, 8, x, 240, pm ? "pm" : "am", 0, k->dim);
  lock_lines(t, u);
  unsigned m = 0;
  if (snooze_at >= 0) { small_draw(x, 52, "Snoozed", k->dim); fmt_hm(t, (unsigned)(snooze_at / 60000 % 1440)); }
  else if (next_alarm(&m)) { small_draw(x, 52, "Alarm", k->dim); fmt_hm(t, m); }
  else t[0] = 0;
  if (t[0]) font_draw(info_font(), x, 63, t, k->fg);
  if (u[0]) {
    small_draw(x, 92, cd_state != CD_IDLE ? "Countdown" : "Stopwatch", k->dim);
    fmt_hms(u, cd_state != CD_IDLE ? (cd_left_ms() + 999) / 1000 : sw_ms() / 1000);
    font_draw(info_font(), x, 103, u, k->fg);
  }
  small_draw(x, 136, "Hold START", k->dim);
  small_draw(x, 146, "to unlock", k->dim);
}

/* Analog clock: hands, and the next alarm as a short orange hand. */
static const int16_t sin60[16] = {0, 107, 213, 316, 416, 512, 602, 685, 761, 828, 887, 935, 974, 1002, 1018, 1024};
static int isin(unsigned k) {                    /* sin(k * 6 degrees) * 1024 */
  k %= 60;
  if (k <= 15) return sin60[k];
  if (k <= 30) return sin60[30 - k];
  if (k <= 45) return -sin60[k - 30];
  return -sin60[60 - k];
}
static void dot(int x, int y, int r, uint16_t c) { ui_fill(x - r, y - r, 2 * r + 1, 2 * r + 1, c); }
static void hand(int cx, int cy, unsigned pos, unsigned len, int r, uint16_t c) {   /* pos: 0..59 from 12 */
  int ex = cx + isin(pos) * (int)len / 1024, ey = cy - isin(pos + 15) * (int)len / 1024;
  int n = (int)len;
  for (int i = 0; i <= n; i++) dot(cx + (ex - cx) * i / n, cy + (ey - cy) * i / n, r, c);
}
#define AN_X 120
#define AN_Y 62
#define AN_R 56
static void lock_analog(const struct lock_look *k, int full) {
  unsigned now = now_minute(), m = 0;
  char t[64], u[64];
  if (!full) {                                     /* (the countdown's second) */
    lock_lines(t, u);
    ui_fill(0, 133, 240, 17, k->bg);
    info_center(info_font() == FONT_BIG ? 133 : info_font() == FONT_MEDIUM ? 135 : 137, u, info_color(k->dim, k->fg));
    return;
  }
  ui_fill(0, 0, 240, 160, k->bg);
  /* 5.0: a smaller face for the Medium and Big text, so its lines stay below it */
  int ay = info_font() == FONT_BIG ? 56 : info_font() == FONT_MEDIUM ? 59 : AN_Y;
  int ar = info_font() == FONT_BIG ? 48 : info_font() == FONT_MEDIUM ? 52 : AN_R;
  for (unsigned i = 0; i < 60; i++) {
    int x = AN_X + isin(i) * ar / 1024, y = ay - isin(i + 15) * ar / 1024;
    dot(x, y, i % 5 ? 0 : (i % 15 ? 1 : 2), i % 5 ? k->dim : k->fg);
  }
  if (snooze_at >= 0) m = (unsigned)(snooze_at / 60000 % 1440);
  if (snooze_at >= 0 || next_alarm(&m)) hand(AN_X, ay, (m % 720) / 12, 30 * ar / AN_R, 1, C_ORANGE);
  hand(AN_X, ay, (now % 720) / 12, 34 * ar / AN_R, 2, k->fg);
  hand(AN_X, ay, now % 60, 52 * ar / AN_R, 1, k->fg);
  dot(AN_X, ay, 3, k->fg);
  lock_lines(t, u);
  info_center(info_font() == FONT_BIG ? 118 : info_font() == FONT_MEDIUM ? 121 : 124, t, info_color(k->dim, k->fg));
  info_center(info_font() == FONT_BIG ? 133 : info_font() == FONT_MEDIUM ? 135 : 137, u, info_color(k->dim, k->fg));
  center_small(150, LOCK_HINT, k->dim);
}

/* Info panel: the time with seconds, the next alarm with a bar that fills
 * as it comes, a countdown with its bar, the stopwatch. */
static void bar(int y, uint32_t part, uint32_t whole, const struct lock_look *k, uint16_t c) {
  ui_fill(12, y, 216, 5, k->dim);
  if (whole) ui_fill(12, y, (int)(216u * (part > whole ? whole : part) / whole), 5, c);
}
static void lock_info(const struct lock_look *k) {
  char c[8], t[64], u[64];
  int pm;
  uint32_t tod = clock_tod_ms();
  fmt_clock(c, tod / 60000u, &pm);
  ui_fill(0, 0, 240, 140, k->bg);
  int w = digits_width(&digits_big, c), x = (240 - w - 24) / 2;
  digits_draw(&digits_big, x, 8, c, k->fg, k->bg);
  fmt_2(t, tod / 1000u % 60u)[0] = 0;
  txt_draw(x + w + 6, 30, 0, 240, t, 0, k->fg);
  if (save.set.time_format == FMT_12H) small_draw(x + w + 6, 14, pm ? "pm" : "am", k->dim);
  lock_lines(t, u);
  font_draw(info_fit(t, 228), 12, info_font() == FONT_BIG ? 56 : info_font() == FONT_MEDIUM ? 58 : 61, t, k->fg);
  int64_t left = next_ring_ms();
  if (snooze_at >= 0) bar(74, (uint32_t)(snooze_minutes[save.set.snooze] * 60000 - (left > 0 ? left : 0)), snooze_minutes[save.set.snooze] * 60000u, k, C_ORANGE);
  else if (left >= 0) bar(74, (uint32_t)(86400000 - left), 86400000u, k, C_ORANGE);
  int y = 86;
  if (u[0] && cd_state != CD_IDLE) {
    font_draw(info_font(), 12, y + 1, u, k->fg);
    uint32_t total = ((uint32_t)save.set.count_h * 3600 + save.set.count_m * 60u + save.set.count_s) * 1000u;
    bar(y + 18, cd_left_ms(), total, k, 0x7e8a);
    y += 30;
  }
  if (sw_run || sw_acc) {
    char *o = fmt_s(t, sw_run ? "Stopwatch " : "Stopwatch stopped ");
    fmt_hms(o, sw_ms() / 1000);
    font_draw(info_font(), 12, y + 1, t, k->fg);
  }
}

static void lock_screen(void) {
  volatile struct gbv_stats *s = STATS;
  s->locked = 1;
  unsigned style = save.set.lock_style < LOCK_STYLES ? save.set.lock_style : LOCK_LIGHT;
  s->lock_screen = style;
  int redraw = 1;
  uint32_t shown = ~0u, shown_min = ~0u, hint_until = 0, step = ~0u;
  for (;;) {
    if (redraw) {
      ui_begin();
      s->screen = SCR_LOCK;
      input_reset();
      shown = shown_min = step = ~0u;
      hint_until = s->vblanks + 600;           /* Drifting: the hint for 10 s */
      redraw = 0;
    }
    frame();
    if (check_events()) { redraw = 1; continue; }
    uint32_t tod = clock_tod_ms(), sec = tod / 1000u, min = tod / 60000u;
    int full = shown == ~0u;
    if (sec != shown) {
      shown = sec;
      struct lock_look k = style == LOCK_NIGHT ? look_night : style == LOCK_LIGHT || style == LOCK_BIG_LIGHT || style == LOCK_ANALOG_LIGHT || style == LOCK_DRIFT ? look_light : look_dark;
      switch (style) {
      case LOCK_BIG_LIGHT: if (min != shown_min || timer_shown()) lock_big(&k, min != shown_min); break;
      case LOCK_ANALOG:
      case LOCK_ANALOG_LIGHT: if (min != shown_min || timer_shown()) lock_analog(&k, min != shown_min); break;
      case LOCK_INFO:
        lock_info(&k);
        if (full) { ui_fill(0, 140, 240, 20, k.bg); center_small(148, LOCK_HINT, k.dim); }
        break;
      case LOCK_DRIFT: {
        int dx, dy;
        drift_offset(min, &dx, &dy);
        int hint = s->vblanks < hint_until;
        lock_classic(&k, dx, dy, 0);
        if (hint) center_small(148, LOCK_HINT, k.dim);
        break;
      }
      case LOCK_SUNRISE: {
        unsigned st = sunrise_step();
        k = sunrise_look(st);
        if (st != step) { step = st; full = 1; }
      } /* fall through */
      default:
        lock_classic(&k, 0, 0, !full);
        if (full) { ui_fill(0, 140, 240, 20, k.bg); center_small(148, LOCK_HINT, k.dim); }
        break;
      }
      shown_min = min;
    }
    input_frame();
    if ((input_held & KEY_START) && input_held_for(KEY_START) >= HOLD) break;
  }
  s->locked = 0;
  input_reset();
  input_guard();
}

/* ---- the main loop ---- */
static void new_alarm(void) {
  unsigned n = alarm_count();
  if (n >= MAX_ALARMS) return;
  unsigned m = now_minute();
  if (!time_edit("New alarm", 0, &m, SCR_SETTIME, 0)) return;
  struct alarm *a = &save.alarm[n];
  memset(a, 0, sizeof *a);
  a->minute = (uint16_t)m;
  a->used = a->on = 1;
  a->reserved[0] = 0xA5;
  alarm_sort();
  for (unsigned j = 0; j < MAX_ALARMS; j++)
    if (save.alarm[j].reserved[0] == 0xA5) { save.alarm[j].reserved[0] = 0; main_sel = j + 1; }
  save_now();
}

static void main_loop(void) {
  unsigned prev = 0, a_armed = 0, b_armed = 0, chord = 0;
  uint32_t rep[2] = {0, 0};
  int redraw = 1;
  for (;;) {
    if (redraw) { input_reset(); draw_view(); prev = input_held; a_armed = b_armed = 0; redraw = 0; }
    frame();
    if (check_events()) { redraw = 1; continue; }
    unsigned p = input_frame(), h = input_held, rel = prev & ~h;
    prev = h;
    if (p & KEY_A) a_armed = 1;
    if (p & KEY_B) b_armed = 1;
    /* L + R: lock */
    if ((h & (KEY_L | KEY_R)) == (KEY_L | KEY_R) && (p & (KEY_L | KEY_R))) { chord = 1; lock_screen(); redraw = 1; continue; }
    if (chord) { if (!(h & (KEY_L | KEY_R))) chord = 0; rel &= ~(KEY_L | KEY_R); }
    if (rel & KEY_L) { view = (view + 2) % 3; redraw = 1; continue; }
    if (rel & KEY_R) { view = (view + 1) % 3; redraw = 1; continue; }
    /* B held 1 s: the clock */
    if (b_armed && (h & KEY_B) && input_held_for(KEY_B) >= HOLD) {
      b_armed = 0;
      if (view != VIEW_CLOCK) { view = VIEW_CLOCK; redraw = 1; continue; }
    }
    int b_tap = b_armed && (rel & KEY_B), a_tap = a_armed && (rel & KEY_A), a_hold = 0;
    if (rel & KEY_B) b_armed = 0;
    if (rel & KEY_A) a_armed = 0;
    if (a_armed && (h & KEY_A) && input_held_for(KEY_A) >= HOLD) { a_armed = 0; a_hold = 1; }
    if (view == VIEW_CLOCK) {
      draw_clock(0);
      if (cd_state != CD_IDLE || sw_run) {
        static uint32_t hs = ~0u;
        uint32_t t = cd_state != CD_IDLE ? cd_left_ms() / 1000 : sw_ms() / 1000;
        if (t != hs) { hs = t; draw_header(); }
      }
      if (p & KEY_SELECT) { settings_screen(); redraw = 1; continue; }
      if (p & KEY_START) { import_screen(); redraw = 1; continue; }
      unsigned n = alarm_count(), old = main_sel;
      for (unsigned j = 0; j < 2; j++) {
        unsigned key = j ? KEY_DOWN : KEY_UP;
        int step = 0;
        if (p & key) { step = 1; rep[j] = vblank_count + REPEAT_FIRST; }
        else if ((h & key) && (int32_t)(vblank_count - rep[j]) >= 0) { step = 1; rep[j] = vblank_count + REPEAT_NEXT; }
        if (!step) continue;
        if (j && main_sel < n) main_sel++;
        if (!j && main_sel > 0) main_sel--;
      }
      if (main_sel != old) {
        unsigned ot = main_top;
        if (main_sel < main_top) main_top = main_sel;
        if (main_sel >= main_top + LIST_ROWS) main_top = main_sel - LIST_ROWS + 1;
        if (ot != main_top) draw_list();
        else { draw_alarm_row(old); draw_alarm_row(main_sel); }
        STATS->sel = main_sel;
      }
      if (a_tap) {
        if (main_sel == 0) { new_alarm(); redraw = 1; continue; }
        struct alarm *a = &save.alarm[main_sel - 1];
        a->on ^= 1;
        if (!a->on && snooze_at >= 0 && snooze_minute == a->minute) snooze_at = -1;   /* (a snooze of it ends too) */
        save_now();
        draw_alarm_row(main_sel);
        shown_min = ~0u;
        draw_clock(1);
      }
      if (a_hold && main_sel > 0) {
        int at = alarm_page(main_sel - 1);
        main_sel = at < 0 ? (main_sel > 1 ? main_sel - 1 : 0) : (unsigned)at + 1;
        redraw = 1;
        continue;
      }
    } else if (view == VIEW_STOPWATCH) {
      draw_stopwatch(0);
      if (p & KEY_A) {
        if (sw_run) { sw_acc += clock_run_ms() - sw_start; sw_run = 0; }
        else { sw_start = clock_run_ms(); sw_run = 1; }
        draw_stopwatch(1);
        hint_again();
      }
      if (b_tap && !sw_run) { sw_acc = 0; draw_stopwatch(1); hint_again(); }
      STATS->stopwatch_ms = sw_ms();
    } else {
      draw_countdown(0);
      if (p & KEY_A) {
        if (cd_state == CD_RUN) { cd_left = cd_left_ms(); cd_state = CD_PAUSE; }
        else if (cd_state == CD_PAUSE) { cd_end = clock_run_ms() + cd_left; cd_state = CD_RUN; }
        else if (cd_set_s()) { cd_end = clock_run_ms() + cd_set_s() * 1000; cd_state = CD_RUN; save_now(); }
        draw_countdown(1);
        hint_again();
      }
      if (b_tap && cd_state != CD_IDLE) { cd_state = CD_IDLE; draw_countdown(1); hint_again(); }
      if (cd_state == CD_IDLE) {
        int moved = 0;
        if (p & KEY_LEFT) { cd_field = (cd_field + 2) % 3; moved = 1; }
        if (p & KEY_RIGHT) { cd_field = (cd_field + 1) % 3; moved = 1; }
        for (unsigned j = 0; j < 2; j++) {
          unsigned key = j ? KEY_DOWN : KEY_UP;
          int step = 0;
          if (p & key) { step = 1; rep[j] = vblank_count + REPEAT_FIRST; }
          else if ((h & key) && (int32_t)(vblank_count - rep[j]) >= 0) { step = 1; rep[j] = vblank_count + REPEAT_NEXT; }
          if (!step) continue;
          unsigned d = j ? 0 : 1;
          struct settings *st = &save.set;
          if (cd_field == 0) st->count_h = (uint8_t)(d ? (st->count_h + 1) % 24 : (st->count_h + 23) % 24);
          else if (cd_field == 1) st->count_m = (uint8_t)(d ? (st->count_m + 1) % 60 : (st->count_m + 59) % 60);
          else st->count_s = (uint8_t)(d ? (st->count_s + 1) % 60 : (st->count_s + 59) % 60);
          moved = 1;
        }
        if (moved) draw_countdown(1);
      }
    }
  }
}

static const char *cart_name(unsigned k) {
  switch (k) {
  case CART_SUPERCARD: return "SuperCard";
  case CART_EZFO: return "EZ-Flash Omega";
  case CART_EDGBA: return "EverDrive GBA";
  default: return "none found";
  }
}

int main(void) {
  volatile struct gbv_stats *s = STATS;
  for (unsigned i = 0; i < 0x1000 / 4; i++) ((volatile uint32_t *)GBV_STATS_ADDR)[i] = 0;
  s->magic = GBV_STATS_MAGIC;
  s->state = ST_BOOT;
  ui_begin();
  R32(IRQ_VECTOR) = (uint32_t)irq_handler;
  R16(REG_DISPSTAT) = 1 << 3;                      /* VBlank IRQ */
  R16(REG_IE) = IRQ_VBLANK;
  clock_init();                                    /* the clock's timers and their interrupt */
  R16(REG_IME) = 1;
  ui_message("gbatime", "Reading the SD card...");
  ezfo_irq_live = 1;                               /* our interrupt handler is in RAM */
  FRESULT r = f_mount(&fs, "", 1);
  s->cart = cart_kind;
  /* The ROM's prefetch buffer on (the SuperCard's set-up does it; the
   * Omega's and EverDrive's do not): code in ROM runs faster, the MP3
   * decoder keeps up. The wait states stay as they are (the drivers save
   * and restore this register around their accesses). */
  R16(REG_WAITCNT) |= 0x4000;
  card_ok = r == FR_OK;
  if (card_ok) {
    exfat_repair_dir(&fs, SAVE_DIR, 1);
    gbasd_alloc_hint(&fs, ROOT);
    save_load();
  } else {
    save_load();                                   /* (defaults) */
    static char t[200];
    char *o = fmt_s(t, "No SD card found (");
    o = fmt_u(o, r);
    o = fmt_s(o, ", ");
    o = fmt_s(o, cart_name(cart_kind));
    fmt_s(o, ").\n\nThe clock works without it:\nthe alarms play the built-in\nsound, nothing is saved.\n\nA: OK");
    wait_ok("gbatime", t);
  }
  clock_correction(save.set.correction);
  sound_boost(boost_level());
  ui_tick = app_tick;
  ui_idle = sound_idle;
  s->state = ST_PICKER;
  if (save.set.rtc) {                               /* 5.1: the time from the cart's clock */
    int r = rtc_sync();
    if (r != RTC_OK) { wait_ok("Real-time clock", rtc_problem(r)); set_time(1); }
  } else set_time(1);
  ui_clock = clock_text;
  main_loop();
}
