/* halimj, 2026. GPL-3.0-or-later with the additional permission described in NOTICES.md (linking with the Helix MP3 decoder).
 * gbatime's alarm sound: an .mp3 or .gac file in /gbatime (gbavideo's song
 * decoders, mono), or the built-in alarm (default_sound.h, in ROM), played
 * in a loop until it is stopped; also two pieces of wake-up music kept in
 * the ROM as MP3s. The caller pumps it every refresh. A file
 * that cannot be played (missing, not a song, a card error) is replaced by
 * the built-in alarm, so an alarm is always heard. */
#ifndef GBT_SOUND_H
#define GBT_SOUND_H

enum { SND_NONE, SND_DEFAULT, SND_MP3, SND_GAC, SND_EXT };   /* SND_EXT: the 3DS's other formats */
/* name: a file name in /gbatime, or "" for the built-in alarm. Returns the
 * kind that plays (SND_DEFAULT when the file failed). */
unsigned sound_start(const char *name);
/* Keeps the sound going (decodes ahead; starts again at the end). */
void sound_pump(void);
/* One piece of decoding when the sound wants more (1), else 0: called
 * while waiting for the next refresh instead of halting. */
int sound_idle(void);
void sound_stop(void);
unsigned sound_kind(void);
/* Settings, Volume boost: 0 Off, 1 +3, 2 +6 (default), 3 +9 dB (from the next start). */
void sound_boost(unsigned level);
/* The built-in sounds: "" (the alarm), then music in the ROM, named with a
 * '*' (no file name on the card has one). */
#define SOUND_BUILTINS 2
extern const char *const sound_builtin[SOUND_BUILTINS];
/* What the lists show for a sound's name. */
const char *sound_title(const char *name);
#endif
