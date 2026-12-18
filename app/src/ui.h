/* halimj, 2026. GPL-3.0-or-later.
 * The app's screens in our apps' design (gbamp3, gbareader): white
 * background, black text, a centred title in the 5x7 font, a light-blue
 * selection bar, grey subheadings and separator lines, "Name: Value" rows,
 * long names scrolling in the selected row; drawn into the 8-bit picture
 * of screen.h (Mode 4, two pages). One list widget serves every list: the files, the
 * bookmark question, the menus and settings, the choices. */
#ifndef GBV_UI_H
#define GBV_UI_H
#include <stdint.h>
#include "text.h"

#define C_WHITE 0x7fff
#define C_BLACK 0x0000
#define C_BLUE 0x7f55   /* RGB(170, 210, 255): the selection bar */
#define C_GREY 0x4210
#define C_LIGHT 0x5ef7  /* greyed (unavailable) rows */
#define ROW_Y 16
#define ROW_H 16
#ifdef GBT_PORT
#include "screen.h"
#define ROWS ((unsigned)(SCR_H - ROW_Y) / ROW_H)   /* the DS 11, the 3DS 14 */
#else
#define ROWS 9
#endif

enum { RF_GREY = 1, RF_FOLDER = 2, RF_SEP = 4, RF_CHECK = 8, RF_SUB = 16 };   /* RF_SUB: a grey subheading */
struct row {
  char text[256];
  char right[32];       /* grey, right-aligned (5x7 font) */
  unsigned flags;
};

/* A list: count rows from row(); list_run shows it and returns the key that
 * ends it (one of `exits`: KEY_A, KEY_B, KEY_SELECT, KEY_START) or LIST_LOCK
 * (L+R, when `lock`). Greyed rows and subheadings cannot be selected. */
#define LIST_LOCK 0x10000u
struct list {
  const char *title;
  unsigned count, sel, top;
  unsigned exits, lock, screen;   /* screen: SCR_* for the tests (stats.h) */
  void (*row)(const struct list *l, unsigned i, struct row *out);
  const char *empty;              /* lines shown when count is 0 ('\n' separated) */
};
unsigned list_run(struct list *l);
void list_draw(struct list *l);

void ui_begin(void);     /* the UI screen mode: Mode 4 (screen.h), BG2 unscaled, no sprites */
void ui_fill(int x, int y, int w, int h, uint16_t c);
void ui_header(const char *title, const char *right);
void ui_message(const char *title, const char *lines);   /* a screen of text lines */
/* A choice list (title, options, current one checked): the new choice, or -1 (B). */
int ui_choose(const char *title, const char *const *opts, unsigned n, unsigned cur, unsigned screen);
/* A setting's choice list (gbareader style): A ticks, the list stays open, B leaves: the new choice, or -1 (unchanged). */
int ui_pick(const char *title, const char *const *opts, unsigned n, unsigned cur, unsigned screen);
/* Pages of 9 lines each ('#' starts a grey subheading); Left / Right turn, B ends
 * (0); A on the last page ends too (1). */
int ui_pages(const char *const *titles, const char *const (*lines)[9], unsigned pages, unsigned screen);
/* Called every refresh by the list and page loops: returns 1 when it took
 * the screen (an alarm rang), then the list draws itself again. */
extern int (*ui_tick)(void);
/* 40.0: L+R in any list or About page shows the lock screen (main.c). */
extern void (*ui_lock)(void);
/* Work done while waiting for the next refresh (1: did some, ask again). */
extern int (*ui_idle)(void);
/* The header's right side when a screen gives none (the time). */
extern const char *(*ui_clock)(void);
/* "m:ss" / "h:mm:ss" of ms. */
char *fmt_ms_time(char *o, uint32_t ms);
#endif
