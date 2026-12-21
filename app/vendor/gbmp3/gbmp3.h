/* halimj, 2026. GPL-3.0-or-later.
 * gbmp3: an MP3 (MPEG-1 / 2 / 2.5 Layer III) decoder in fixed point for the
 * Game Boy Advance, also used on the DS. Side info, scale factor and Huffman
 * parsing and their tables come from minimp3 by lieff (CC0, LICENSE.minimp3);
 * the fixed-point dequantization, the hybrid filterbank, the reduced-rate
 * synthesis and its ARM code are this project's.
 *
 * On the GBA only part of the 32 bands can be heard and paid for: the
 * synthesis itself runs with 8, 16 or 32 bands (a 8 band filterbank with the
 * MPEG window taken every 4th sample gives the 32 band one's output at a
 * quarter of the rate), so nothing is computed that is thrown away. */
#pragma once
#include <stdint.h>
enum {
  GBMP3_STEREO = 0,   /* playback: fewer bands at a lower rate, see gbmp3_plan */
  GBMP3_MONO = 1,     /* playback: left + right averaged, more bands */
  GBMP3_FULL = 3      /* every band, every channel, the file's rate */
};
enum { GBMP3_OK = 0, GBMP3_NO_RESERVOIR = -2, GBMP3_BAD_HEADER = -6, GBMP3_BAD_SIDE = -7 };
struct GbMp3Info {
  int channels;     /* of the output: 1 or 2 */
  int rate;         /* the file's sample rate */
  int rate_div;     /* the output's is rate / rate_div */
  int samples;      /* values written (all channels) */
};
#ifndef GBMP3_STEREO_BANDS
#define GBMP3_STEREO_BANDS 8   /* playback at 32 kHz and up: 5.5 kHz of 44.1 */
#endif
#define GBMP3_ARENA 14848u   /* bytes (8-aligned) gbmp3_init needs */
#define GBMP3_HUFF_BYTES 4328u
#ifdef GBMP3_HUFF_COPY   /* the Huffman table's place in RAM, given before the first frame (4-aligned) */
void gbmp3_huff_at(void *ram);
#endif
void gbmp3_init(void *arena, int mode);
/* One whole frame of `bytes` bytes at `frame`. pcm: up to 2304 values,
 * interleaved. GBMP3_NO_RESERVOIR: the frame needs earlier ones (after a
 * seek); it is kept for the next. After this and GBMP3_BAD_SIDE nothing is
 * written, but *info is right: that much silence keeps the time. */
int gbmp3_decode(const uint8_t *frame, int bytes, int16_t *pcm, struct GbMp3Info *info);
/* First MP3 sync word in p[0, n), or -1. */
int gbmp3_sync(const uint8_t *p, int n);
