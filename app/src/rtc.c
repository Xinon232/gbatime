/* halimj, 2026. GPL-3.0-or-later.
 * The cartridge real-time clock (rtc.h): a Seiko S-3511 on the cartridge's
 * GPIO port (0x080000C4 data, C6 direction, C8 control), as Pokemon carts
 * and the flashcarts that give games a clock have it. Pins: bit 0 SCK,
 * bit 1 SIO, bit 2 CS. Commands go out highest bit first, data bytes lowest
 * bit first, all in BCD.
 *
 * Only used when the user turned the clock on (Secret Settings): on a cart
 * without it these addresses are the ROM (reads give the ROM's bytes, which
 * never pass the checks below; a SuperCard may take the writes into its
 * RAM copy of the ROM header area, which the app does not read again). */
#include "rtc.h"
#include "edgba_pro.h"

#define GPIO_DATA (*(volatile uint16_t *)0x080000C4u)
#define GPIO_DIR (*(volatile uint16_t *)0x080000C6u)
#define GPIO_CNT (*(volatile uint16_t *)0x080000C8u)
#define SCK 1u
#define SIO 2u
#define CS 4u
#define CMD_STATUS 0x62u
#define CMD_DATETIME 0x64u
#define RD 1u
#define ST_POWER 0x80u                  /* status: the clock lost its power (time not valid) */
#define ST_24H 0x40u

static void out(uint16_t v, unsigned times) { while (times--) GPIO_DATA = v; }

static void begin(void) {
  GPIO_CNT = 1;                         /* the port readable */
  GPIO_DIR = SCK | SIO | CS;            /* all out (first: pins not set to out ignore writes) */
  out(SCK, 1);
  out(SCK | CS, 1);
}
static void end(void) { out(SCK, 2); }

static void cmd(unsigned c) {
  for (int i = 7; i >= 0; i--) {
    uint16_t b = (uint16_t)(((c >> i) & 1u) << 1);
    out(b | CS, 3);                     /* SCK low (held a little: slow carts) */
    out(b | SCK | CS, 1);
  }
}
static void put(unsigned v) {
  for (int i = 0; i < 8; i++) {
    uint16_t b = (uint16_t)(((v >> i) & 1u) << 1);
    out(b | CS, 3);
    out(b | SCK | CS, 1);
  }
}
static unsigned get(void) {
  unsigned v = 0;
  for (int i = 0; i < 8; i++) {
    out(CS, 4);
    out(SCK | CS, 1);
    v = (v >> 1) | ((GPIO_DATA & SIO) ? 0x80u : 0u);
  }
  return v;
}

static unsigned status(void) {
  begin();
  cmd(CMD_STATUS | RD);
  GPIO_DIR = SCK | CS;                  /* SIO in */
  unsigned s = get();
  end();
  return s;
}
static void set_status(unsigned s) {
  begin();
  cmd(CMD_STATUS);
  put(s);
  end();
}

static int bcd(unsigned v, unsigned max) {   /* -1: not BCD or above max */
  if ((v & 15u) > 9u || (v >> 4) > 9u) return -1;
  unsigned n = (v >> 4) * 10u + (v & 15u);
  return n > max ? -1 : (int)n;
}
static unsigned to_bcd(unsigned n) { return (n / 10u) << 4 | n % 10u; }

static int take(const uint8_t *b, struct rtc_time *t) {   /* the clock's 7 bytes */
  int y = bcd(b[0], 99), mo = bcd(b[1], 12), d = bcd(b[2], 31), h = bcd(b[4] & 0x3Fu, 23), mi = bcd(b[5], 59),
      se = bcd(b[6] & 0x7Fu, 59);
  if (y < 0 || mo < 1 || d < 1 || h < 0 || mi < 0 || se < 0) return RTC_NONE;
  t->year = (uint16_t)(2000 + y);
  t->month = (uint8_t)mo;
  t->day = (uint8_t)d;
  t->hour = (uint8_t)h;
  t->minute = (uint8_t)mi;
  t->second = (uint8_t)se;
  return RTC_OK;
}

int rtc_read(struct rtc_time *t) {
  uint8_t b[7];
  if (edpro_on) {                       /* EverDrive GBA Pro: its own clock, through its driver */
    if (edpro_clock(b)) return RTC_NONE;
    return take(b, t);
  }
  unsigned s = status();
  if (s == 0xFFu) return RTC_NONE;      /* nothing answers (the ROM's bytes; all zero bytes fail the date checks) */
  if (s & ST_POWER) return RTC_NOT_SET;  /* never set, or its battery ran out */
  if (!(s & ST_24H)) set_status(ST_24H);     /* 24-hour mode (the time is kept) */
  begin();
  cmd(CMD_DATETIME | RD);
  GPIO_DIR = SCK | CS;
  for (int i = 0; i < 7; i++) b[i] = (uint8_t)get();
  end();
  return take(b, t);
}

static unsigned weekday(unsigned y, unsigned m, unsigned d) {   /* 0 Sunday (Sakamoto) */
  static const uint8_t k[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (m < 3) y--;
  return (y + y / 4 - y / 100 + y / 400 + k[m - 1] + d) % 7u;
}

int rtc_write(const struct rtc_time *t) {
  if (t->year < 2000 || t->year > 2099 || !t->month || t->month > 12 || !t->day || t->day > 31 || t->hour > 23 ||
      t->minute > 59 || t->second > 59)
    return -1;
  if (edpro_on) {
    uint8_t b[7] = {(uint8_t)to_bcd(t->year - 2000u), (uint8_t)to_bcd(t->month), (uint8_t)to_bcd(t->day), 0,
                    (uint8_t)to_bcd(t->hour), (uint8_t)to_bcd(t->minute), (uint8_t)to_bcd(t->second)};
    return edpro_set_clock(b) ? -1 : 0;
  }
  set_status(ST_24H);                   /* (also clears the power flag) */
  begin();
  cmd(CMD_DATETIME);
  put(to_bcd(t->year - 2000u));
  put(to_bcd(t->month));
  put(to_bcd(t->day));
  put(weekday(t->year, t->month, t->day));
  put(to_bcd(t->hour));
  put(to_bcd(t->minute));
  put(to_bcd(t->second));
  end();
  return 0;
}
