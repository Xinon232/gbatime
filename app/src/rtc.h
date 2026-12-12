/* Halim Jarrar, 2026. GPL-3.0-or-later.
 * The cartridge real-time clock (Seiko S-3511 on the GPIO port), for carts
 * that give games one. Off by default (Secret Settings > Real-time clock):
 * not every flashcart has it. */
#ifndef APP_RTC_H
#define APP_RTC_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

struct rtc_time {
  uint16_t year;                        /* 2000..2099 */
  uint8_t month, day, hour, minute, second;
};

enum { RTC_OK = 0, RTC_NONE = -1, RTC_NOT_SET = -2 };

/* The date and time: RTC_OK, RTC_NONE (no clock answers) or RTC_NOT_SET
 * (a clock that lost its power or was never set). */
int rtc_read(struct rtc_time *t);
/* Sets the clock (24-hour mode). 0, or -1 for a value out of range. */
int rtc_write(const struct rtc_time *t);

#ifdef __cplusplus
}
#endif
#endif
