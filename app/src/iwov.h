/* Halim Jarrar, 2026. GPL-3.0-or-later.
 * The IWRAM overlay place (gbatime.ld): the GAC decoder (IWOV_GAC) or
 * gbamp3's MP3 decoder (IWOV_MP3), whichever the alarm sound needs. */
#ifndef GBV_IWOV_H
#define GBV_IWOV_H
enum { IWOV_NONE, IWOV_GAC, IWOV_MP3 };
void iwov_use(unsigned which);
unsigned iwov_now(void);
#endif
