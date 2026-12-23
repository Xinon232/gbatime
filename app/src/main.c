/* halimj, 2026. GPL-3.0-or-later.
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
 * - Ringing: A stops, B snoozes (Settings: 2, 5 or 10 min); unanswered,
 *   the alarm stops after 5 minutes and "Missed alarm" stays on screen.
 * - L + R locks (the screen stays on, dark, with the time; the keys do
 *   nothing) until START is held 1 s; an alarm still rings.
 * - Settings: Set time, Time format (18:56 / 6:56 pm), Snooze, Countdown
 *   sound, Clock correction (seconds a day), Credits. */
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

#define VERSION "40.0"
#define HOLD 60u                  /* refreshes: a key held 1 s */
#define RING_MS (5u * 60000u)     /* an unanswered alarm rings this long */
#define REPEAT_FIRST 24u
#define REPEAT_NEXT 5u
#define LIST_FIRST 24u                 /* the alarm list: Up / Down held repeats after 0.4 s, then every 8 frames (as gbavocab) */
#define LIST_NEXT 8u
#define C_DARK 0x0842             /* the lock screen */
#define C_DIM 0x2d6b
/* The screen (screen.h): the GBA's 240 x 160; the DS 256 x 192, the 3DS
 * 320 x 240 or 400 x 240 (GBT_PORT). DX / DY: what centres a 240 x 160
 * picture on it (the stopwatch, the countdown, the lock screens). */
#ifdef GBT_PORT
#define DX ((SCR_W - 240) / 2)
#define DY ((SCR_H - 160) / 2)
#else
#define DX 0
#define DY 0
#endif

static FATFS fs;
static int card_ok;

/* ---- small things ---- */
/* To the next refresh; the alarm sound decodes meanwhile (sound_idle). */
static void frame(void) {
  scr_present();
  uint32_t v = vblank_count;
  while (vblank_count == v)
    if (!sound_idle()) halt();
#ifdef GBT_PORT
  if (port_width_changed()) { memset(scr, scr_color(C_WHITE), sizeof scr); scr_dirty(0, SCR_H); ui_resized = 1; }
#endif
}
/* 1 once after the 3DS switched to a screen of another width (X held): draw it all again */
static int resized(void) {
#ifdef GBT_PORT
  if (ui_resized) { ui_resized = 0; return 1; }
#endif
  return 0;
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

/* 6.0 Settings, Clock font: SuperFW. The UI font's digits, enlarged by whole
 * pixels to about the height of the Inter digits they replace (same layout:
 * centred in that height), all digits as wide as the widest. */
static struct { int ready; uint16_t cols[11][16]; uint8_t adv[11], w[11]; uint8_t top, h, dw; } sfw;
static void sfw_init(void) {
  if (sfw.ready) return;
  unsigned lo = 16, hi = 0;
  sfw.dw = 0;
  for (unsigned g = 0; g < 11; g++) {
    char c[2] = {g == 10 ? ':' : (char)('0' + g), 0};
    unsigned n = txt_columns(c, 0, 16, sfw.cols[g]), w = 0;
    for (unsigned i = 0; i < 16; i++)
      for (unsigned j = 0; j < 16; j++)
        if (sfw.cols[g][i] >> j & 1) { if (j < lo) lo = j; if (j > hi) hi = j; if (i + 1 > w) w = i + 1; }
    sfw.adv[g] = (uint8_t)n;
    sfw.w[g] = (uint8_t)w;
    if (g < 10 && w > sfw.dw) sfw.dw = (uint8_t)w;
  }
  sfw.top = (uint8_t)lo;
  sfw.h = (uint8_t)(hi >= lo ? hi - lo + 1 : 1);
  sfw.ready = 1;
}
static int sfw_on(void) { return save.set.clock_font == 1; }
static unsigned sfw_scale(const struct digit_font *f) {
  sfw_init();
  unsigned k = (f->height + sfw.h / 2) / sfw.h;
  return k ? k : 1;
}
static int dig_w(const struct digit_font *f, char c) {
  if (!sfw_on()) return f->width[dig_of(c)];
  unsigned k = sfw_scale(f), g = dig_of(c);
  return (int)(k * (g == 10 ? sfw.w[10] + 2u : sfw.dw + 1u));      /* one (enlarged) pixel apart; the colon two */
}

static int digits_width(const struct digit_font *f, const char *s) {
  int w = 0;
  for (; *s; s++) w += dig_w(f, *s);
  return w;
}

/* The width of the first n characters. */
static int digits_prefix(const struct digit_font *f, const char *s, unsigned n) {
  int w = 0;
  for (unsigned i = 0; i < n && s[i]; i++) w += dig_w(f, s[i]);
  return w;
}

static void sfw_draw(const struct digit_font *f, int x, int y, const char *s, uint16_t fg, uint16_t bg) {
  unsigned k = sfw_scale(f);
  uint8_t cf = (uint8_t)scr_color(fg), cb = (uint8_t)scr_color(bg);
  int y0 = y + ((int)f->height - (int)(sfw.h * k)) / 2;
  /* (enlarged by whole pixels the digits can be a little taller than the
   * font's height: clear and redraw all of their rows, or the edge of the
   * previous digit stays behind) */
  int top = y0 < y ? y0 : y, bot = y0 + (int)(sfw.h * k) > y + (int)f->height ? y0 + (int)(sfw.h * k) : y + (int)f->height;
  ui_fill(x, top, digits_width(f, s), bot - top, bg);
  scr_dirty(top, bot);
  for (; *s; s++) {
    unsigned g = dig_of(*s);
    int cw = dig_w(f, *s);
    int gx = x + (cw - (int)(sfw.w[g] * k)) / 2;               /* centred in its advance */
    for (unsigned i = 0; i < sfw.w[g]; i++)
      for (unsigned j = 0; j < sfw.h; j++) {
        if (!(sfw.cols[g][i] >> (sfw.top + j) & 1)) continue;
        for (unsigned b = 0; b < k; b++) {
          int yy = y0 + (int)(j * k + b);
          if (yy < 0 || yy >= SCR_H) continue;
          int xx = gx + (int)(i * k);
          for (unsigned a = 0; a < k; a++)
            if (xx + (int)a >= 0 && xx + (int)a < SCR_W) scr[yy * SCR_W + xx + (int)a] = cf;
        }
      }
    x += cw;
  }
  (void)cb;
}

static void digits_draw(const struct digit_font *f, int x, int y, const char *s, uint16_t fg, uint16_t bg) {
  if (sfw_on()) { sfw_draw(f, x, y, s, fg, bg); return; }
  uint8_t pal[16];
  for (unsigned a = 0; a < 16; a++) pal[a] = (uint8_t)scr_color(mix(fg, bg, a));
  scr_dirty(y, y + (int)f->height);
  for (; *s; s++) {
    unsigned g = dig_of(*s), w = f->width[g], bpr = (w + 1) / 2;
    const uint8_t *d = f->data + f->offset[g];
    for (unsigned j = 0; j < f->height; j++) {
      int yy = y + (int)j;
      if (yy < 0 || yy >= SCR_H) continue;
      uint8_t *p = scr + yy * SCR_W;
      const uint8_t *row = d + j * bpr;
      for (unsigned i = 0; i < w; i++) {
        int xx = x + (int)i;
        if (xx < 0 || xx >= SCR_W) continue;
        unsigned v = row[i >> 1];
        p[xx] = pal[(i & 1) ? v >> 4 : v & 15];
      }
    }
    x += (int)w;
  }
}

static void center_text(int y, const char *t, uint16_t fg) {
  txt_draw((SCR_W - (int)txt_width(t)) / 2, y, 0, SCR_W, t, 0, fg);
}
static void center_small(int y, const char *t, uint16_t fg) {
  small_draw((SCR_W - (int)small_width(t)) / 2, y, t, fg);
}

/* ---- state ---- */
enum { VIEW_STOPWATCH, VIEW_CLOCK, VIEW_COUNTDOWN };
static unsigned view = VIEW_CLOCK;
static const char *const view_names[3] = {"Stopwatch", "Clock", "Countdown"};
/* stopwatch (running ms, clock.h) */
static int sw_run;
static int64_t sw_start, sw_acc;
/* 6.1: the last three lap times (A while running); the fourth replaces the first */
static uint32_t sw_laps[3];
static unsigned sw_lap_n;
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
static void rtc_follow(void);

/* Shown after an alarm rang out unanswered; A or B closes it (alarms still ring). */
static void missed(unsigned what, unsigned minute) {
  STATS->missed++;
  for (;;) {
    ui_begin();
    ui_header("gbatime", clock_text());
    ui_fill(0, ROW_Y, SCR_W, SCR_H - ROW_Y, C_WHITE);
    center_text(40 + DY, what == RING_ALARM ? "Missed alarm" : "Countdown ended", C_BLACK);
    char t[48], *o = t;
    if (what == RING_ALARM) { o = fmt_s(o, "Alarm "); fmt_hm(o, minute); }
    else fmt_s(o, "Nobody stopped it.");
    center_text(64 + DY, t, C_GREY);
    center_small(SCR_H - 20, "A: OK", C_GREY);
    STATS->screen = SCR_MISSED;
    stats_text(what == RING_ALARM ? "Missed alarm" : "Countdown ended");
    input_reset();
    int again = 0;
    while (!again) {
      frame();
      if (check_events() || resized()) { again = 1; continue; }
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
  ui_fill(0, 0, SCR_W, SCR_H, C_WHITE);
  char t[48], *o = t;
  if (what == RING_ALARM) { o = fmt_s(o, "Alarm "); fmt_hm(o, minute); }
  else fmt_s(o, "Time is up");
  center_text(100 + DY, t, C_BLACK);
  center_small(SCR_H - 14, what == RING_ALARM ? "A: Stop      B: Snooze" : "A: Stop", C_GREY);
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
    if (resized()) {                /* (the 3DS's X: the other screen) */
      ui_fill(0, 0, SCR_W, SCR_H, C_WHITE);
      center_text(100 + DY, t, C_BLACK);
      center_small(SCR_H - 14, what == RING_ALARM ? "A: Stop      B: Snooze" : "A: Stop", C_GREY);
      shown = flash = ~0u;
    }
    uint32_t tod = clock_tod_ms();
    unsigned sec = tod / 60000u, f = (vblank_count / 30u) & 1;   /* (sec: the minute shown) */
    if (f != flash) {               /* the bar blinks */
      flash = f;
      ui_fill(0, 0, SCR_W, 22, f ? C_BLUE : C_WHITE);
      center_text(3, what == RING_ALARM ? "Alarm" : "Countdown", C_BLACK);
    }
    if (sec != shown) {
      shown = sec;
      char c[16];
      int pm;
      fmt_clock(c, tod / 60000u, &pm);
      ui_fill(0, 30 + DY, SCR_W, 60, C_WHITE);
      int w = digits_width(&digits_big, c), x = (SCR_W - w) / 2;
      digits_draw(&digits_big, x, 36 + DY, c, C_BLACK, C_WHITE);
      if (save.set.time_format == FMT_12H) txt_draw(x + w + 4, 58 + DY, 0, SCR_W, pm ? "pm" : "am", 0, C_GREY);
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
  rtc_follow();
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
  unsigned armed = 0;               /* keys pressed here: only they repeat when held */
  for (;;) {
    if (redraw) {
      ui_begin();
      ui_header(title, clock_is_set ? 0 : "");
      ui_fill(0, ROW_Y, SCR_W, SCR_H - ROW_Y, C_WHITE);
      if (line) center_text(22 + DY / 2, line, C_GREY);
      center_small(SCR_H - 28, "Up / Down: change   Left / Right: move", C_GREY);
      center_small(SCR_H - 14, no_cancel ? "A: OK" : "A: OK      B: Cancel", C_GREY);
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
      int w = digits_width(f, c), extra = twelve ? 34 : 0, x = (SCR_W - w - extra) / 2;
      ui_fill(0, 44 + DY, SCR_W, 62, C_WHITE);
      digits_draw(f, x, 48 + DY, c, C_BLACK, C_WHITE);
      if (twelve) txt_draw(x + w + 6, 70 + DY, 0, SCR_W, pm ? "pm" : "am", 0, C_BLACK);
      int fx, fw;
      if (field == 0) { fx = x; fw = digits_prefix(f, c, hl); }
      else if (field == 1) { fx = x + digits_prefix(f, c, hl + 1); fw = digits_prefix(f, c + hl + 1, 2); }
      else { fx = x + w + 4; fw = 22; }
      ui_fill(fx + 2, 48 + DY + f->height + 4, fw - 4, 4, C_BLUE);
      STATS->sel = field;
      STATS->tod_ms = (h * 60 + m) * 60000u;
    }
    frame();
    if (app_tick() || resized()) { redraw = 1; continue; }
    unsigned p = input_frame(), held = input_held, nf = twelve ? 3 : 2;
    armed = (armed & held) | p;
    if (p & KEY_A) { *minute = h * 60 + m; return 1; }
    if ((p & KEY_B) && !no_cancel) return 0;
    if (p & KEY_LEFT) { field = (field + nf - 1) % nf; dirty = 1; }
    if (p & KEY_RIGHT) { field = (field + 1) % nf; dirty = 1; }
    for (unsigned j = 0; j < 2; j++) {
      unsigned key = j ? KEY_DOWN : KEY_UP;
      int step = 0;
      if (p & key) { step = 1; rep[j] = vblank_count + REPEAT_FIRST; }
      else if ((armed & held & key) && (int32_t)(vblank_count - rep[j]) >= 0) { step = 1; rep[j] = vblank_count + REPEAT_NEXT; }
      if (!step) continue;
      unsigned up = !j;
      if (field == 0) h = up ? (h + 1) % 24 : (h + 23) % 24;
      else if (field == 1) m = up ? (m + 1) % 60 : (m + 59) % 60;
      else h = (h + 12) % 24;
      dirty = 1;
    }
  }
}

/* ---- the cart's real-time clock (Settings, General). 6.0: looked for once at
 * the first start; when it answers, the time comes from it at every start and
 * Set time is gone (the flashcart's menu sets the clock). ---- */
/* Reads it and sets the clock from it: RTC_OK, RTC_NONE or RTC_NOT_SET. */
/* The SuperCard has no clock, and keeps its RAM copy of the ROM writable: the
 * clock's port (0x080000C4..C9) would be written into the app itself. */
#ifdef GBT_PORT
static int rtc_allowed(void) { return 1; }           /* the DS's and 3DS's own clock (port: rtc_read) */
#define PORT_CLOCK_PROBED save.set.reserved[0]       /* (the GBA's rtc_probed is its cart's: kept apart) */
#else
static int rtc_allowed(void) { return cart_kind != CART_SUPERCARD; }
#endif
static int rtc_get(uint32_t *tod) {
  struct rtc_time t;
  int r = rtc_allowed() ? rtc_read(&t) : RTC_NONE;
  volatile struct gbv_stats *s = STATS;
  s->rtc_reads++;
  s->rtc_state = r == RTC_OK ? 1u : r == RTC_NOT_SET ? 3u : 2u;
  if (r == RTC_OK) *tod = ((uint32_t)t.hour * 3600u + t.minute * 60u + t.second) * 1000u;
  return r;
}
/* With Real-Time Clock On the GBA's own timer runs uncorrected (6.5: the
 * clock is read again every 30 s, so Clock correction is not used then). */
static void apply_correction(void) { clock_correction(save.set.rtc ? 0 : save.set.correction); }
static int rtc_sync(void) {
  uint32_t tod;
  int r = rtc_get(&tod);
  if (r != RTC_OK) return r;
  clock_set(tod);
  clock_was_set();
  return RTC_OK;
}
/* 6.5: while On, the time is taken from the cart's clock every 30 s (before,
 * only at the start: the GBA's timer then drifted on its own all night). A
 * failed read changes nothing. */
static int64_t rtc_next_ms;
static void rtc_follow(void) {
  if (!save.set.rtc || !clock_is_set) return;
  int64_t now = clock_run_ms();
  if (now < rtc_next_ms) return;
  rtc_next_ms = now + 30000;
  uint32_t tod;
  if (rtc_get(&tod) == RTC_OK) clock_follow(tod);
}
static const char *rtc_problem(int r) {
#ifdef GBT_PORT
  (void)r;
  return "The console's clock could not\nbe read. Set it in the\nsystem settings.";
#endif
  return r == RTC_NOT_SET ? "The cart's clock has not been\nset (or its battery is empty).\nSet it in the flashcart's\nmenu." :
                            "No real-time clock answers.\nCheck the clock setting in the\nflashcart's menu.";
}

static void set_time(int first) {
  unsigned m = clock_is_set ? now_minute() : 12 * 60;
  if (!time_edit(first ? "Set the time" : "Set time", first ? "What time is it?" : 0, &m, SCR_SETTIME, first)) return;
  clock_set(m * 60000u);
  clock_was_set();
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
  if (i >= snd_files) {                            /* 6.1: the last row, under a line: import more */
    strcpy(o->text, "Import sounds...");
    o->flags |= RF_SEP;
    return;
  }
  const char *n = browse_name(i);
  strncpy(o->text, n, sizeof o->text - 1);
  if (i == 0) o->flags |= RF_SEP;                  /* (a line between the built-in sounds and the imported ones) */
  if (!strcmp(n, snd_cur)) o->flags |= RF_CHECK;
}

static void import_screen(int from_list);

/* name: SOUND_NAME bytes; A picks (1), B leaves it (0). START plays / stops a preview.
 * 6.1: the two built-in sounds, a line, the imported sounds, a line, Import sounds. */
static int pick_sound(const char *title, char *name) {
  snd_files = card_ok ? browse_scan(ROOT, BROWSE_FILES) : 0;
  snd_cur = name;
  struct list l = {.title = title, .count = snd_files + SOUND_BUILTINS + 1, .exits = KEY_A | KEY_B | KEY_START,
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
    if (l.sel == SOUND_BUILTINS + snd_files) {        /* Import sounds */
      if (k != KEY_A) { if (k == KEY_B) break; continue; }
      if (previewing) { sound_stop(); previewing = 0; }
      import_screen(1);
      snd_files = card_ok ? browse_scan(ROOT, BROWSE_FILES) : 0;   /* (the list again, with the new sounds) */
      l.count = snd_files + SOUND_BUILTINS + 1;
      l.sel = l.count - 1;
      continue;
    }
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
      if (app_tick() || resized()) break;
      if (input_frame() & (KEY_A | KEY_B)) return;
    }
  }
}

static void copy_screen(const char *name, uint64_t done, uint64_t total) {
  ui_fill(20 + DX, 90 + DY, 200, 10, C_LIGHT);
  unsigned w = total ? (unsigned)(done * 200 / total) : 200;
  ui_fill(20 + DX, 90 + DY, (int)w, 10, C_BLUE);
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
  ui_fill(0, ROW_Y, SCR_W, SCR_H - ROW_Y, C_WHITE);
  txt_draw(10, 50 + DY, 10, SCR_W - 10, nm, 0, C_BLACK);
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
      ui_fill(0, ROW_Y, SCR_W, SCR_H - ROW_Y, C_WHITE);
      txt_draw(10, 50 + DY, 10, SCR_W - 10, nm, 0, C_BLACK);
      s->screen = SCR_COPY;
    }
  }
  f_close(&fin);
  if (f_close(&fout) != FR_OK && !e) e = 5;
  if (e) { f_unlink(dst_path); s->imports_failed++; return e; }
  s->imports_ok++;
  return 0;
}

/* from_list: opened from a sound list (6.1; before, START on the clock). */
static void import_screen(int from_list) {
  if (!card_ok) { wait_ok("Import", "There is no SD card."); return; }
  struct list l = {.exits = KEY_A | KEY_B, .screen = SCR_IMPORT, .row = import_row,
#ifdef GBT_FORMATS
                   .empty = "No sound files\nin this folder."};
#else
                   .empty = "No .mp3 or .gb3 files\nin this folder."};
#endif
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
    fmt_s(o, from_list ? "\n\nIt is in the sound list now." : "\n\nPick it for an alarm:\nhold A on the alarm.");
    wait_ok("Import", t);
    rescan = 1;
  }
}

/* The lock screen's designs (Settings: Lock screen). */
enum { LOCK_LIGHT, LOCK_DARK, LOCK_ANALOG_LIGHT, LOCK_ANALOG, LOCK_BIG_LIGHT, LOCK_BIG_DARK, LOCK_BLACK, LOCK_STYLES };   /* 6.4: Black */
/* (pairs in light and dark are named alike; 6.1: Night and Sunrise are gone) */
static const char *const lock_names[LOCK_STYLES] = {"Clock light", "Clock dark", "Analog clock light", "Analog clock dark", "Big clock light", "Big clock dark", "Black"};
static const char *const lock_short[LOCK_STYLES] = {"Clock light", "Clock dark", "Analog light", "Analog dark", "Big light", "Big dark", "Black"};

/* ---- settings ---- */
/* 6.0: in categories, like gbaplanner. On top: Set time (only while the
 * real-time clock is Off: with it On the flashcart sets the time), then the
 * pages General, Alarms, Display, and Credits. */
enum { I_TIME, I_GENERAL, I_ALARMS, I_DISPLAY, I_ABOUT, I_RTC, I_FORMAT, I_FONT, I_CORR, I_SNOOZE, I_VOLUME, I_CDSOUND, I_LOCK, I_INFO, I_SECONDS };
static const uint8_t page_general[] = {I_RTC, I_FORMAT, I_CORR};
static const uint8_t page_alarms[] = {I_SNOOZE, I_VOLUME, I_CDSOUND};
static const uint8_t page_display[] = {I_FONT, I_LOCK, I_SECONDS, I_INFO};
static const char *const info_names[3] = {"Small", "Medium", "Big"};
static const char *const font_names[2] = {"Inter", "SuperFW"};   /* (6.1: SuperFW the default) */
/* Volume boost: 1 + level in the save (0: not set, +6 dB) */
static unsigned boost_level(void) { return save.set.boost >= 1 && save.set.boost <= 4 ? save.set.boost - 1u : 2u; }
static const char *const boost_names[4] = {"Off", "+3 dB", "+6 dB", "+9 dB"};
static const uint8_t *set_items;      /* the page shown (settings_row) */
static void settings_row(const struct list *l, unsigned i, struct row *o) {
  (void)l;
  char *t = o->text;
  switch (set_items[i]) {
  case I_TIME: fmt_s(t, "Set time"); fmt_hm(o->right, now_minute()); break;
  case I_GENERAL: fmt_s(t, "General"); fmt_s(o->right, ">"); break;
  case I_ALARMS: fmt_s(t, "Alarms"); fmt_s(o->right, ">"); break;
  case I_DISPLAY: fmt_s(t, "Display"); fmt_s(o->right, ">"); break;
  case I_RTC: fmt_s(t, save.set.rtc ? "Real-Time Clock: On" : "Real-Time Clock: Off"); break;
  case I_FORMAT: fmt_s(t, save.set.time_format == FMT_12H ? "Time format: 6:56 pm" : "Time format: 18:56"); break;
  case I_FONT: t = fmt_s(t, "Clock font: "); fmt_s(t, font_names[save.set.clock_font ? 1 : 0]); break;
  case I_SNOOZE: t = fmt_s(t, "Snooze: "); t = fmt_u(t, snooze_minutes[save.set.snooze]); fmt_s(t, " min"); break;
  case I_VOLUME: t = fmt_s(t, "Volume boost: "); fmt_s(t, boost_names[boost_level()]); break;
  case I_CDSOUND: t = fmt_s(t, "Countdown sound: "); strncpy(t, sound_title(save.countdown_sound), 200); break;
  case I_LOCK: t = fmt_s(t, "Lock screen: "); fmt_s(t, lock_short[save.set.lock_style < LOCK_STYLES ? save.set.lock_style : 0]); break;
  case I_SECONDS: fmt_s(t, save.set.seconds ? "Display seconds: On" : "Display seconds: Off"); break;
  case I_INFO: t = fmt_s(t, "Timer text size: "); fmt_s(t, info_names[save.set.info_size < 3 ? save.set.info_size : 0]); break;
  case I_CORR: {
    int c = save.set.correction;
    t = fmt_s(t, "Clock correction: ");
    if (c > 0) *t++ = '+';
    if (c < 0) { *t++ = '-'; c = -c; }
    t = fmt_u(t, (uint32_t)c);
    fmt_s(t, " s a day");
    break;
  }
  default: fmt_s(t, "Credits"); o->flags |= RF_SEP; break;
  }
}

static const char *const about_titles[5] = {"Credits", "Controls", "Controls", "Sounds and the time", "Parts made by others"};
static const char *const about_lines[5][9] = {
    {"gbatime " VERSION, "(c) 2026 halimj", "GPL-3.0-or-later", "No warranty.",
     "#Source:", "github.com/Xinon232/gbatime", "#More apps:", "halimj.itch.io", ""},
    {"#Clock", "A: alarm on / off", "Hold A 1 s: edit alarm", "START: edit alarm (as hold A)", "L / R: stopwatch, countdown",
     "#Everywhere", "SELECT: settings, L + R: lock", "Hold B 1 s: back to the clock", "Hold START 1 s: unlock"},
#ifdef GBT_PORT
    {"#Ringing", "A: stop", "B: snooze", "#Stopwatch", "A: start / lap, B: stop / reset", "#Countdown", "Up / Down, Left / Right: set",
     "A: start / pause, B: reset", "Hold X 1 s: the other screen"},
#ifdef GBT_FORMATS
    {"#Sounds", ".mp3 .gb3 .flac .wav .ogg", ".opus .m4a .aac on the card.", "Import sounds... in a sound", "list copies one in.",
     "#The time", "From the console's clock", "(Settings, General). Off:", "set it at every start."},
    {"#Digits: Inter (SIL OFL 1.1)", "#Built-in sounds: CC0", "#MP3: gbmp3, minimp3 (CC0)", PORT_SD_LINE,
     "#Fonts: SuperFW (GPL), 5x7", "#Arabic: Ghoulam (CC BY 4.0)", "#Base: gbavideo, gbamp3", "#AAC: FAAD2 (c) Nero AG (GPL)",
     "#Opus, OpenDSP...: NOTICES.md"},
#else
    {"#Sounds", "Put .mp3 or .gb3 files on the", "card. Import sounds... in a", "sound list copies one in.",
     "#The time", "From the console's clock", "(Settings, General). Off:", "set it at every start.", ""},
    {"#Digits: Inter (SIL OFL 1.1)", "#Built-in sounds: CC0", "#MP3: gbmp3, minimp3 (CC0)", PORT_SD_LINE,
     "#Fonts: SuperFW (GPL), 5x7", "#Arabic: Ghoulam by Imad AlFil,", "CC BY 4.0", "#Base: gbavideo, gbamp3",
     "More in NOTICES.md"},
#endif
#else
    {"#Ringing", "A: stop", "B: snooze", "#Stopwatch", "A: start / lap, B: stop / reset", "#Countdown", "Up / Down, Left / Right: set",
     "A: start / pause, B: reset", ""},
    {"#Sounds", "Put .mp3 or .gb3 files on the", "card. Import sounds... in a", "sound list copies one in.",
     "#The time", "Carts with a clock: the time", "comes from it (Settings,", "General). Others: set it at", "every start."},
    {"#Digits: Inter (SIL OFL 1.1)", "#Built-in sounds: CC0", "#MP3: gbmp3, minimp3 (CC0)", "#SD card: gbaSD and FatFs",
     "#Fonts: SuperFW (GPL), 5x7", "#Arabic: Ghoulam by Imad AlFil,", "CC BY 4.0", "#Base: gbavideo, gbamp3",
     "More in NOTICES.md"},
#endif
};

/* Real-Time Clock Off -> On: the clock is read at once; it stays Off when
 * none answers (or it has not been set). */
static void rtc_turn_on(void) {
  int r = rtc_sync();
  if (r == RTC_OK) {
    save.set.rtc = 1;
    apply_correction();
    rtc_next_ms = clock_run_ms() + 30000;
    save_now();
    static char t[80];
    char *o = fmt_s(t, "Clock found. The time is\nnow taken from it: ");
    fmt_hm(o, now_minute());
    wait_ok("Real-Time Clock", t);
  } else {
    static char t[200];
    char *o = fmt_s(t, rtc_problem(r));
    fmt_s(o, "\nReal-Time Clock stays Off.");
    wait_ok("Real-Time Clock", t);
  }
}

static void set_choose(const char *title, const char *const *opts, unsigned n, uint8_t *v) {
  int c = ui_pick(title, opts, n, *v < n ? *v : 0, SCR_CHOICE);
  if (c >= 0 && (unsigned)c != *v) { *v = (uint8_t)c; save_now(); }
}

static void set_boost(unsigned v) {
  save.set.boost = (uint8_t)(v + 1);
  sound_boost(v);
  save_now();
}

/* One page of Settings: items[n] (the top page: built each time, Set time
 * comes and goes with the real-time clock). */
static void settings_page(const char *title, const uint8_t *items, unsigned n, unsigned screen) {
  struct list l = {.title = title, .count = n, .exits = KEY_A | KEY_B | KEY_SELECT | KEY_LEFT | KEY_RIGHT, .screen = screen, .row = settings_row};
  uint8_t top[5];
  const uint8_t *fixed = items;
  for (;;) {
    if (fixed == page_general) {                      /* 6.5: Clock correction only while Real-Time Clock is Off */
      unsigned k = save.set.rtc ? 2u : 3u;
      if (l.count && k != l.count && l.sel >= k) l.sel = k - 1;
      l.count = k;
      items = page_general;
    }
    if (!items) {                                     /* the top page */
      unsigned k = 0;
      if (!save.set.rtc) top[k++] = I_TIME;
      top[k++] = I_GENERAL; top[k++] = I_ALARMS; top[k++] = I_DISPLAY; top[k++] = I_ABOUT;
      if (l.count && k != l.count) l.sel = k > l.count ? l.sel + 1 : l.sel ? l.sel - 1 : 0;   /* (the same row stays selected) */
      l.count = k;
      set_items = top;
    } else set_items = items;
    ui_begin();
    unsigned key = list_run(&l);
    unsigned it = set_items[l.sel];
    if (key == KEY_LEFT || key == KEY_RIGHT) {
      if (it == I_VOLUME) set_boost((boost_level() + (key == KEY_RIGHT ? 1u : 3u)) % 4u);   /* changed right on the row */
      continue;
    }
    if (key != KEY_A) return;
    switch (it) {
    case I_GENERAL: settings_page("General", page_general, sizeof page_general, SCR_SET_GENERAL); break;
    case I_ALARMS: settings_page("Alarms", page_alarms, sizeof page_alarms, SCR_SET_ALARMS); break;
    case I_DISPLAY: settings_page("Display", page_display, sizeof page_display, SCR_SET_DISPLAY); break;
    case I_VOLUME: set_boost((boost_level() + 1u) % 4u); break;   /* A: the next level (Off after +9) */
    case I_TIME: set_time(0); break;
    case I_RTC:
      if (save.set.rtc) { save.set.rtc = 0; apply_correction(); save_now(); }     /* Off: Set time (and Clock correction) are back */
      else rtc_turn_on();
      break;
    case I_FORMAT: { static const char *const opts[2] = {"18:56", "6:56 pm"}; set_choose("Time format", opts, 2, &save.set.time_format); break; }
    case I_FONT: set_choose("Clock font", font_names, 2, &save.set.clock_font); break;
    case I_SNOOZE: { static const char *const opts[3] = {"2 min", "5 min", "10 min"}; set_choose("Snooze", opts, 3, &save.set.snooze); break; }
    case I_CDSOUND: {
      char nm[SOUND_NAME];
      strcpy(nm, save.countdown_sound);
      if (pick_sound("Countdown sound", nm) && strcmp(nm, save.countdown_sound)) { strcpy(save.countdown_sound, nm); save_now(); }
      break;
    }
    case I_LOCK: set_choose("Lock screen", lock_names, LOCK_STYLES, &save.set.lock_style); break;
    case I_INFO: set_choose("Timer text size", info_names, 3, &save.set.info_size); break;
    case I_SECONDS: save.set.seconds ^= 1; save_now(); break;     /* 6.1: on every lock screen */
    case I_CORR: {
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
      int c = ui_pick("Clock correction", opts, 121, (unsigned)(save.set.correction + 60), SCR_CHOICE);
      if (c >= 0 && c - 60 != save.set.correction) {
        save.set.correction = (int8_t)(c - 60);
        clock_correction(save.set.correction);
        save_now();
      }
      break;
    }
    default: ui_pages(about_titles, about_lines, 5, SCR_ABOUT); break;
    }
  }
}
static void settings_screen(void) { settings_page("Settings", 0, 0, SCR_SETTINGS); }

/* ---- the three views ---- */
static unsigned main_sel, main_top;     /* the clock's list: 0 "New alarm", 1.. the alarms */
#define LIST_Y 80
#ifdef GBT_PORT
#define LIST_ROWS ((unsigned)(SCR_H - 16 - LIST_Y) / ROW_H)   /* the DS 6, the 3DS 9 */
#else
#define LIST_ROWS 4
#endif

static void footer(void) {
  ui_fill(0, SCR_H - 15, SCR_W, 15, C_WHITE);
  ui_fill(0, SCR_H - 16, SCR_W, 1, C_GREY);
  int x = 0, w[3], total = 0;
  for (unsigned i = 0; i < 3; i++) total += w[i] = (int)small_width(view_names[i]);
  int gap = (SCR_W - total) / 4;
  x = gap;
  for (unsigned i = 0; i < 3; i++) {
    if (i == view) ui_fill(x - 4, SCR_H - 14, w[i] + 8, 12, C_BLUE);
    small_draw(x, SCR_H - 12, view_names[i], i == view ? C_BLACK : C_GREY);
    x += w[i] + gap;
  }
}

/* The sound's name between the time and the switch (x 200): right-aligned,
 * cut with "..." when it is longer. */
#define SND_X0 76
#define SND_X1 (SCR_W - 48)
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
  ui_fill(0, y, SCR_W, ROW_H, bg);
  if (i > n) return;
  if (i == 0) {
    txt_draw_bg(6, y, 6, SCR_W - 6, n < MAX_ALARMS ? "+ New alarm" : "+ New alarm (10 at most)", 0, n < MAX_ALARMS ? C_BLACK : C_LIGHT, bg);
    return;
  }
  const struct alarm *a = &save.alarm[i - 1];
  char t[16];
  fmt_hm(t, a->minute);
  txt_draw_bg(6, y, 6, 120, t, 0, a->on ? C_BLACK : C_GREY, bg);
  char snd[SOUND_NAME + 4], nm[SOUND_NAME + 4];
  strcpy(nm, sound_title(a->sound));
  small_fit(nm, SND_X1 - SND_X0, snd);
  small_draw(SND_X1 - (int)small_width(snd), y + 5, snd, C_GREY);
  /* a switch: on (blue, right) / off (grey, left) */
  ui_fill(SCR_W - 40, y + 4, 28, 9, a->on ? 0x5e88 : C_LIGHT);
  ui_fill(a->on ? SCR_W - 21 : SCR_W - 39, y + 5, 8, 7, C_WHITE);
}

static void draw_list(void) {
  unsigned n = alarm_count();
  if (main_sel > n) main_sel = n;
  if (main_sel < main_top) main_top = main_sel;
  if (main_sel >= main_top + LIST_ROWS) main_top = main_sel - LIST_ROWS + 1;
  for (unsigned r = 0; r < LIST_ROWS; r++) {
    unsigned i = main_top + r;
    if (i > n) ui_fill(0, LIST_Y + (int)r * ROW_H, SCR_W, ROW_H, C_WHITE);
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
  unsigned f = info_fit(s, SCR_W - 4);
  font_draw(f, (SCR_W - (int)line_width(f, s)) / 2, y, s, c);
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
      font_draw(f, (SCR_W - (int)line_width(f, r)) / 2, f == FONT_BIG ? 0 : 2, r, C_BLACK);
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
  int w = digits_width(&digits_big, c), x = (SCR_W - w - 26) / 2;
  if (force || tod / 60000u != shown_min) {
    ui_fill(0, ROW_Y, SCR_W, 50, C_WHITE);
    digits_draw(&digits_big, x, 20, c, C_BLACK, C_WHITE);
    if (save.set.time_format == FMT_12H) txt_draw(x + w + 5, 44, 0, SCR_W, pm ? "pm" : "am", 0, C_GREY);
    char t[64];
    next_text(t);
    ui_fill(0, 63, SCR_W, 16, C_WHITE);
    info_center(info_y(67), t, info_color(C_GREY, C_BLACK));
    ui_fill(0, LIST_Y - 1, SCR_W, 1, C_GREY);
    shown_min = tod / 60000u;
  }
  ui_fill(x + w + 5, 22, 22, 16, C_WHITE);
  txt_draw(x + w + 5, 22, 0, SCR_W, ss, 0, C_GREY);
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
    x0 = (SCR_W - w0 - 28) / 2;
    ui_fill(0, 30 + DY, SCR_W, 46, C_WHITE);
    digits_draw(&digits_big, x0, 34 + DY, c, sw_run || !ms ? C_BLACK : C_GREY, C_WHITE);
  }
  ui_fill(x0 + w0 + 2, 58 + DY, 28, 16, C_WHITE);
  txt_draw(x0 + w0 + 2, 58 + DY, 0, SCR_W, f, 0, C_GREY);
}

/* 6.1: the lap times under the stopwatch, in their places 1-3 (the newest black) */
static void draw_laps(void) {
  ui_fill(0, 80 + DY, SCR_W, 30, C_WHITE);
  unsigned n = sw_lap_n < 3 ? sw_lap_n : 3;
  for (unsigned slot = 0; slot < n; slot++) {
    /* the lap in this place: the newest k with (k - 1) % 3 == slot */
    unsigned k = sw_lap_n - (sw_lap_n - 1 - slot) % 3;
    if (k > sw_lap_n || k == 0) continue;
    uint32_t ms = sw_laps[slot];
    char t[32], *o = fmt_s(t, "Lap ");
    o = fmt_u(o, k);
    o = fmt_s(o, "   ");
    o = fmt_hms(o, ms / 1000);
    *o++ = '.';
    fmt_2(o, ms / 10 % 100);
    center_small(81 + DY + (int)slot * 10, t, k == sw_lap_n ? C_BLACK : C_GREY);
  }
  STATS->file_index = sw_lap_n;                     /* (tests: laps taken; the newest's time) */
  STATS->bookmark_frame = sw_lap_n ? sw_laps[(sw_lap_n - 1) % 3] : 0;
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
  if (w > SCR_W - 4) { f = &digits_mid; w = digits_width(f, c); }
  int x = (SCR_W - w) / 2;
  ui_fill(0, 26 + DY, SCR_W, 56, C_WHITE);
  digits_draw(f, x, 30 + DY, c, cd_state == CD_RUN ? C_BLACK : cd_state == CD_PAUSE ? C_GREY : C_BLACK, C_WHITE);
  if (cd_state == CD_IDLE) {      /* the field being set */
    unsigned hl = left / 3600 >= 10 ? 2 : 1, at = cd_field == 0 ? 0 : cd_field == 1 ? hl + 1 : hl + 4;
    int fx = x + digits_prefix(f, c, at), fw = digits_prefix(f, c + at, cd_field == 0 ? hl : 2);
    ui_fill(fx + 2, 30 + DY + f->height + 4, fw - 4, 4, C_BLUE);
  }
  STATS->countdown_ms = cd_left_ms();
  STATS->sel = cd_field;
}

static const char *view_hint(void) {
  switch (view) {
  case VIEW_STOPWATCH: return sw_run ? "A: lap      B: stop" : sw_ms() ? "A: go on      B: reset" : "A: start";
  case VIEW_COUNTDOWN:
    return cd_state == CD_RUN ? "A: pause      B: reset" : cd_state == CD_PAUSE ? "A: go on      B: reset" : "Up / Down: set      A: start";
  default: return "";
  }
}

static void draw_view(void) {
  ui_begin();
  ui_fill(0, 0, SCR_W, SCR_H, C_WHITE);
  draw_header();
  if (view == VIEW_CLOCK) {
    shown_min = ~0u;
    draw_clock(1);
    draw_list();
    STATS->screen = SCR_CLOCK;
  } else {
    if (view == VIEW_STOPWATCH) { draw_stopwatch(1); draw_laps(); }
    else draw_countdown(1);
    ui_fill(0, 110 + DY, SCR_W, 20, C_WHITE);
    center_small(118 + DY, view_hint(), C_GREY);
    STATS->screen = view == VIEW_STOPWATCH ? SCR_STOPWATCH : SCR_COUNTDOWN;
  }
  footer();
  STATS->main_view = view;
}

static void hint_again(void) {
  ui_fill(0, 110 + DY, SCR_W, 20, C_WHITE);
  center_small(118 + DY, view_hint(), C_GREY);
}

/* ---- lock ---- */
#define LOCK_HINT "Hold START or SELECT to unlock"
#define RGB(r, g, b) ((uint16_t)((r) | (g) << 5 | (b) << 10))
#define C_ORANGE RGB(31, 15, 0)

struct lock_look { uint16_t bg, fg, dim; };
static const struct lock_look look_dark = {C_DARK, 0x6318, C_DIM}, look_light = {C_WHITE, C_BLACK, C_GREY},
  look_black = {C_BLACK, RGB(12, 12, 12), RGB(7, 7, 7)};   /* 6.4: Black: shown for a few seconds after a key */
#define BLACK_PEEK_S 5u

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


/* Clock light / dark: the time (6.1: and the seconds) and two lines. */
static void lock_classic(const struct lock_look *k, int dx, int dy, int hint) {
  char c[8], t[64], u[64];
  int pm;
  uint32_t tod = clock_tod_ms();
  fmt_clock(c, tod / 60000u, &pm);
  lock_lines(t, u);
  int w = digits_width(&digits_big, c), x = (SCR_W - w) / 2 + dx;
  dy += DY;
  ui_fill(0, 0, SCR_W, hint ? SCR_H - 20 : SCR_H, k->bg);
  digits_draw(&digits_big, x, 36 + dy, c, k->fg, k->bg);
  if (save.set.time_format == FMT_12H) small_draw(x + w + 4, 68 + dy, pm ? "pm" : "am", k->dim);
  if (save.set.seconds) {                          /* 6.1: the seconds, small, at the top right of the digits */
    char ss[4];
    fmt_2(ss, tod / 1000u % 60);
    txt_draw(x + w + 4, 38 + dy, 0, SCR_W, ss, 0, k->dim);
  }
  int gap = info_font() == FONT_BIG ? 17 : info_font() == FONT_MEDIUM ? 14 : 13;
  unsigned f = info_fit(t, SCR_W - 4);
  font_draw(f, (SCR_W - (int)line_width(f, t)) / 2 + dx, 96 + dy, t, info_color(k->dim, k->fg));
  if (u[0]) { f = info_fit(u, SCR_W - 4); font_draw(f, (SCR_W - (int)line_width(f, u)) / 2 + dx, 96 + gap + dy, u, info_color(k->dim, k->fg)); }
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
  int r = 12 + DX + 2 * digits_huge.width[0];     /* right of the digits */
  int x = r + 12, y = DY;
  if (full) {
    ui_fill(0, 0, SCR_W, SCR_H, k->bg);
    digits_draw(&digits_huge, r - digits_width(&digits_huge, hh), 4 + y, hh, k->fg, k->bg);
    digits_draw(&digits_huge, 12 + DX, 83 + y, mm, k->fg, k->bg);
  } else {
    ui_fill(x, 0, SCR_W - x, SCR_H, k->bg);
  }
  if (save.set.seconds) {                          /* 6.1: the seconds in the column, and a bar filling in the minute */
    char ss[4];
    uint32_t s = clock_tod_ms() / 1000u % 60;
    fmt_2(ss, s);
    digits_draw(&digits_mid, x, 4 + y, ss, k->fg, k->bg);
    int bw = 240 + DX - 8 - x;
    ui_fill(x, 44 + y, bw, 3, k->dim == C_GREY ? C_LIGHT : k->dim);
    ui_fill(x, 44 + y, bw * (int)(s + 1) / 60, 3, k->fg);
    if (save.set.time_format == FMT_12H) small_draw(x + digits_width(&digits_mid, ss) + 4, 30 + y, pm ? "pm" : "am", k->dim);
  } else if (save.set.time_format == FMT_12H) txt_draw(x, 8 + y, x, SCR_W, pm ? "pm" : "am", 0, k->dim);
  lock_lines(t, u);
  unsigned m = 0;
  if (snooze_at >= 0) { small_draw(x, 52 + y, "Snoozed", k->dim); fmt_hm(t, (unsigned)(snooze_at / 60000 % 1440)); }
  else if (next_alarm(&m)) { small_draw(x, 52 + y, "Alarm", k->dim); fmt_hm(t, m); }
  else t[0] = 0;
  if (t[0]) font_draw(info_font(), x, 63 + y, t, k->fg);
  if (u[0]) {
    small_draw(x, 92 + y, cd_state != CD_IDLE ? "Countdown" : "Stopwatch", k->dim);
    fmt_hms(u, cd_state != CD_IDLE ? (cd_left_ms() + 999) / 1000 : sw_ms() / 1000);
    font_draw(info_font(), x, 103 + y, u, k->fg);
  }
  small_draw(x, 126 + y, "Hold START", k->dim);
  small_draw(x, 136 + y, "or SELECT", k->dim);
  small_draw(x, 146 + y, "to unlock", k->dim);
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
#define AN_X (SCR_W / 2)
#define AN_Y 62
#define AN_R 56
/* the DS and 3DS: the face as much larger as the screen is taller, the lines under it at the bottom */
#define AN_K(v) ((v) * SCR_H / 160)
#define AN_B (SCR_H - 160)
static void lock_analog(const struct lock_look *k, int full) {
  unsigned now = now_minute(), m = 0;
  char t[64], u[64];
  if (!full) {                                     /* (the countdown's second) */
    lock_lines(t, u);
    ui_fill(0, 133 + AN_B, SCR_W, 17, k->bg);
    info_center(AN_B + (info_font() == FONT_BIG ? 133 : info_font() == FONT_MEDIUM ? 135 : 137), u, info_color(k->dim, k->fg));
    return;
  }
  ui_fill(0, 0, SCR_W, SCR_H, k->bg);
  /* 5.0: a smaller face for the Medium and Big text, so its lines stay below it */
  int ay = AN_K(info_font() == FONT_BIG ? 56 : info_font() == FONT_MEDIUM ? 59 : AN_Y);
  int ar = AN_K(info_font() == FONT_BIG ? 48 : info_font() == FONT_MEDIUM ? 52 : AN_R);
  for (unsigned i = 0; i < 60; i++) {
    int x = AN_X + isin(i) * ar / 1024, y = ay - isin(i + 15) * ar / 1024;
    dot(x, y, i % 5 ? 0 : (i % 15 ? 1 : 2), i % 5 ? k->dim : k->fg);
  }
  if (snooze_at >= 0) m = (unsigned)(snooze_at / 60000 % 1440);
  if (snooze_at >= 0 || next_alarm(&m)) hand(AN_X, ay, (m % 720) / 12, 30 * ar / AN_K(AN_R), 1, C_ORANGE);
  hand(AN_X, ay, (now % 720) / 12, 34 * ar / AN_K(AN_R), 2, k->fg);
  hand(AN_X, ay, now % 60, 52 * ar / AN_K(AN_R), 1, k->fg);
  if (save.set.seconds) hand(AN_X, ay, clock_tod_ms() / 1000u % 60, 54 * ar / AN_K(AN_R), 0, RGB(31, 6, 6));   /* 6.1: a thin red seconds hand */
  dot(AN_X, ay, 3, k->fg);
  lock_lines(t, u);
  info_center(AN_B + (info_font() == FONT_BIG ? 118 : info_font() == FONT_MEDIUM ? 121 : 124), t, info_color(k->dim, k->fg));
  info_center(AN_B + (info_font() == FONT_BIG ? 133 : info_font() == FONT_MEDIUM ? 135 : 137), u, info_color(k->dim, k->fg));
  center_small(SCR_H - 10, LOCK_HINT, k->dim);
}

static void lock_screen(void) {
  volatile struct gbv_stats *s = STATS;
  s->locked = 1;
  scr_set_night(save.set.night, 1);               /* 6.8: the lock screen in its own colours */
  unsigned style = save.set.lock_style < LOCK_STYLES ? save.set.lock_style : LOCK_LIGHT;
  s->lock_screen = style;
  int redraw = 1, peeking = 0;
  uint32_t shown = ~0u, shown_min = ~0u, peek_end = 0;
  for (;;) {
    if (redraw) {
      ui_begin();
      s->screen = SCR_LOCK;
      input_reset();
      shown = shown_min = ~0u;
      redraw = 0;
      peeking = 0; peek_end = 0;
    }
    frame();
    if (check_events() || resized()) { redraw = 1; continue; }
    uint32_t tod = clock_tod_ms(), sec = tod / 1000u, min = tod / 60000u;
    if (style == LOCK_BLACK) {                    /* 6.4: black; a key shows the time for a few seconds */
      if (peek_end > sec + BLACK_PEEK_S) peek_end = 0;   /* (past midnight) */
      int p = sec < peek_end;
      if (p != peeking) { peeking = p; shown = ~0u; }
      s->screen_off = (uint32_t)!p;               /* (tests: the screen is all black) */
    }
    int full = shown == ~0u;
    if (sec != shown) {
      shown = sec;
      struct lock_look k = style == LOCK_LIGHT || style == LOCK_BIG_LIGHT || style == LOCK_ANALOG_LIGHT ? look_light : look_dark;
      int every = timer_shown() || save.set.seconds;    /* (redrawn each second) */
      switch (style) {
      case LOCK_BIG_DARK:
      case LOCK_BIG_LIGHT: if (min != shown_min || every) lock_big(&k, min != shown_min); break;
      case LOCK_ANALOG:
      case LOCK_ANALOG_LIGHT: if (min != shown_min || every) lock_analog(&k, min != shown_min || save.set.seconds); break;
      case LOCK_BLACK:
        if (peeking) {
          lock_classic(&look_black, 0, 0, !full);
          if (full) { ui_fill(0, SCR_H - 20, SCR_W, 20, C_BLACK); center_small(SCR_H - 12, LOCK_HINT, look_black.dim); }
        } else if (full) ui_fill(0, 0, SCR_W, SCR_H, C_BLACK);
        break;
      default:
        lock_classic(&k, 0, 0, !full);
        if (full) { ui_fill(0, SCR_H - 20, SCR_W, 20, k.bg); center_small(SCR_H - 12, LOCK_HINT, k.dim); }
        break;
      }
      shown_min = min;
    }
    if (input_frame() && style == LOCK_BLACK) peek_end = sec + BLACK_PEEK_S;   /* (any key: the time) */
    if ((input_held & KEY_START) && input_held_for(KEY_START) >= HOLD) break;
    if ((input_held & KEY_SELECT) && input_held_for(KEY_SELECT) >= HOLD) break;
  }
  /* 6.8: SELECT held unlocks into night mode, START into day mode (saved) */
  unsigned night = (input_held & KEY_SELECT) && !(input_held & KEY_START) ? 1u : 0u;
  if (night != save.set.night) { save.set.night = (uint8_t)night; save_now(); }
  scr_set_night(night, 0);
  s->night = night;
  s->locked = 0;
  s->screen_off = 0;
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
  unsigned armed = 0;               /* keys pressed here: only they repeat when held */
  int redraw = 1;
  for (;;) {
    if (redraw) { input_reset(); draw_view(); prev = input_held; a_armed = b_armed = armed = 0; redraw = 0; }
    frame();
    if (check_events() || resized()) { redraw = 1; continue; }
    unsigned p = input_frame(), h = input_held, rel = (prev | p) & ~h;   /* (p & ~h: pressed and let go while the screen was drawn) */
    armed = (armed & h) | p;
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
    if (p & KEY_SELECT) { settings_screen(); redraw = 1; continue; }   /* (6.1: in every view) */
    if (view == VIEW_CLOCK) {
      draw_clock(0);
      if (cd_state != CD_IDLE || sw_run) {
        static uint32_t hs = ~0u;
        uint32_t t = cd_state != CD_IDLE ? cd_left_ms() / 1000 : sw_ms() / 1000;
        if (t != hs) { hs = t; draw_header(); }
      }
      if (p & KEY_START) {                         /* 6.1: the selected alarm's page (as holding A); on New alarm: a new one */
        if (main_sel == 0) { new_alarm(); redraw = 1; continue; }
        a_armed = 0;
        a_hold = 1;
      }
      unsigned n = alarm_count(), old = main_sel;
      for (unsigned j = 0; j < 2; j++) {
        unsigned key = j ? KEY_DOWN : KEY_UP;
        int step = 0;
        if (p & key) { step = 1; rep[j] = vblank_count + LIST_FIRST; }
        else if ((armed & h & key) && (int32_t)(vblank_count - rep[j]) >= 0) { step = 1; rep[j] = vblank_count + LIST_NEXT; }
        if (!step) continue;
        if (j && main_sel < n) main_sel++;
        else if (!j && main_sel > 0) main_sel--;
        else if (p & key) main_sel = j ? 0 : n;   /* 6.6: a fresh press past either end wraps (as gbavocab); holding stops there */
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
      /* 6.1: A starts / takes a lap time / goes on; B stops / resets */
      if (p & KEY_A) {
        if (sw_run) { sw_laps[sw_lap_n % 3] = sw_ms(); sw_lap_n++; draw_laps(); }
        else { sw_start = clock_run_ms(); sw_run = 1; draw_stopwatch(1); hint_again(); }
      }
      if (p & KEY_B) {
        if (sw_run) { sw_acc += clock_run_ms() - sw_start; sw_run = 0; draw_stopwatch(1); hint_again(); b_armed = 0; b_tap = 0; }
      }
      if (b_tap && !sw_run) { sw_acc = 0; sw_lap_n = 0; draw_stopwatch(1); draw_laps(); hint_again(); }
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
          else if ((armed & h & key) && (int32_t)(vblank_count - rep[j]) >= 0) { step = 1; rep[j] = vblank_count + REPEAT_NEXT; }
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

#ifndef GBT_PORT
static const char *cart_name(unsigned k) {
  switch (k) {
  case CART_SUPERCARD: return "SuperCard";
  case CART_EZFO: return "EZ-Flash Omega";
  case CART_EDGBA: return "EverDrive GBA";
  case CART_EDPRO: return "EverDrive GBA Pro";
  default: return "none found";
  }
}
#endif

int main(void) {
  volatile struct gbv_stats *s = STATS;
#ifdef GBT_PORT
  s->magic = GBV_STATS_MAGIC;
  s->state = ST_BOOT;
  port_init();                                     /* screens, keys, sound, the refresh (app/port) */
  ui_begin();
  clock_init();
  ui_message("gbatime", "Reading the SD card...");
  FRESULT r = f_mount(&fs, "", 1);
  card_ok = r == FR_OK;
  if (card_ok) port_ready();                       /* (the screen chosen before) */
#else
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
#endif
  if (card_ok) {
    exfat_repair_dir(&fs, SAVE_DIR, 1);
    gbasd_alloc_hint(&fs, ROOT);
    save_load();
    scr_set_night(save.set.night, 0);              /* 6.8: night mode comes back */
    STATS->night = save.set.night;
  } else {
    save_load();                                   /* (defaults) */
    static char t[200];
    char *o = fmt_s(t, "No SD card found (");
    o = fmt_u(o, r);
#ifndef GBT_PORT
    o = fmt_s(o, ", ");
    o = fmt_s(o, cart_name(cart_kind));
#endif
    fmt_s(o, ").\n\nThe clock works without it:\nthe alarms play the built-in\nsound, nothing is saved.\n\nA: OK");
    wait_ok("gbatime", t);
  }
  sound_boost(boost_level());
  ui_tick = app_tick;
  ui_lock = lock_screen;
  ui_idle = sound_idle;
  s->state = ST_PICKER;
  int rr = -1;
#ifdef GBT_PORT
  if (!PORT_CLOCK_PROBED) {                         /* the DS and 3DS: their own clock, On at the first start there */
    PORT_CLOCK_PROBED = 1;
#else
  if (!save.set.rtc_probed) {                       /* 6.0: the first start looks for the cart's clock once */
    save.set.rtc_probed = 1;
#endif
    if (rtc_allowed()) {
      rr = rtc_sync();
      if (rr == RTC_OK) save.set.rtc = 1;
      else if (rr == RTC_NOT_SET) wait_ok("Real-Time Clock", "This cart has a clock, but it\nhas not been set. Set it in\nthe flashcart's menu, then turn\nReal-Time Clock On in\nSettings, General.");
    }
    save_now();
  }
  if (save.set.rtc) {                               /* the time from the cart's clock */
    if (rr != RTC_OK) rr = rtc_sync();
    if (rr != RTC_OK) {                             /* 6.5: e.g. another flashcart: Off (saved), so Set time is there */
      save.set.rtc = 0;
      save_now();
      static char t[200];
      char *o = fmt_s(t, rtc_problem(rr));
      fmt_s(o, "\nReal-Time Clock is now Off:\nset the time.");
      wait_ok("Real-Time Clock", t);
    }
  }
  apply_correction();
  rtc_next_ms = clock_run_ms() + 30000;
  if (!save.set.rtc) set_time(1);
  ui_clock = clock_text;
  main_loop();
}
