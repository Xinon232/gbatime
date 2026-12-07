/* Halim Jarrar, 2026. GPL-3.0-or-later.
 * Keys, read once per frame (gbamp3's v0.8 sampler, without the re-press
 * latching gbamp3 dropped again): the VBlank interrupt samples the keys; a
 * frame's presses are the keys down now that were up at the previous frame.
 * A key pressed and released entirely between two frames (the sound
 * interrupt saw it) counts once, but only when the frames are close
 * together (INPUT_GAP refreshes): after a busy stretch (a card stall, a
 * save) only the keys still down count. Nothing is queued or replayed, and a
 * key held across a busy stretch that went up and down meanwhile is still
 * the same press. */
#ifndef GBV_INPUT_H
#define GBV_INPUT_H
#include <stdint.h>
#define INPUT_GAP 8u        /* refreshes: frames at most this far apart are "two frames" (2.0: 8; after a Volume Boost change
                               the sound is decoded again for up to 7 refreshes with GAC, and a quick second press was lost) */
extern unsigned input_held;     /* keys down at the last input_frame */
/* Samples the keys; returns the presses of this frame. */
unsigned input_frame(void);
/* Starts afresh: keys down now are not presses (after a screen change, a wake). */
void input_reset(void);
/* After a wake or an unlock: no presses until every key has been up for
 * INPUT_QUIET frames (a bouncing START is not a second press; gbamp3). */
#define INPUT_QUIET 6u
/* 4.1: contact bounce (gbamp3 13.3). A key's state follows the keypad at
 * once when its contact had been quiet for INPUT_DEBOUNCE cycles (8 ms)
 * before the change; a change within 8 ms of another waits until the
 * contact has been quiet for 8 ms. A D-pad contact that opened and closed
 * again on release was a second press (about 1 release in 16 while a video
 * played: the sound interrupt reads the keys about every millisecond). */
#define INPUT_DEBOUNCE 134218u
extern volatile uint32_t keys_db_state, keys_db_raw;   /* debounced keys; keys as last read */
/* A key read moved (raw differs from keys_db_state or keys_db_raw): the
 * debounced keys. Called with interrupts off or from the interrupt. */
uint32_t keys_debounce(uint32_t raw);
/* The debounced keys now (interrupts off around the read). */
unsigned keys_debounced(void);
void input_guard(void);
/* Refreshes for which `key` has been held without a break (0: up). */
uint32_t input_held_for(unsigned key);
#endif
