/* halimj, 2026. GPL-3.0-or-later with the additional permission described in NOTICES.md (linking with the Helix MP3 decoder).
 * 5.0: reading a song file (.mp3, .gac) from the card, after gbamp3 17.0's
 * player/src/storage.c: MP3 frame by frame (an ID3v2 tag skipped, ID3v1 /
 * APE tags at the end), GAC block by block with its checked seek table.
 * gbavideo's changes: one file, its buffer given by the player (the stream
 * ring holds it), lost sync found again (junk between frames), and MP3
 * seeking by the file's byte rate (the Xing table of contents when there is
 * one) instead of gbamp3's index of the frames read so far, so a seek step
 * of 30 minutes jumps at once. */
#ifndef GBV_SONGFILE_H
#define GBV_SONGFILE_H
#include <stdint.h>
#include "gac4.h"
#include "mp3_header.h"
#define SF_BUFFER (8192u + 8u)
/* Opens path (kind: SONG_MP3 / SONG_GAC from the name); buf: SF_BUFFER
 * bytes, aligned to 4. 0, or < 0: -1 card error, -3 not a song file of that
 * kind, -4 an old GAC version (reconvert). */
enum { SONG_NONE, SONG_MP3, SONG_GAC, SONG_EXT };   /* SONG_EXT: the 3DS's FLAC, WAV, OGG, Opus, AAC, M4A (GBT_FORMATS) */
unsigned sf_kind_of(const char *name);
int sf_open(const char *path, unsigned kind, uint8_t *buf);
void sf_close(void);
/* The file object while no song is open (the metadata reader borrows it:
 * 600 bytes of EWRAM saved). */
void *sf_spare_fil(void);
unsigned sf_kind(void);
/* MP3: the next frame (1), 0 at the end, < 0 an error. */
int sf_mp3_next(uint8_t **data, unsigned *bytes);
/* MP3: the first frame's header (rate, channels, samples per frame), the
 * audio's first byte and end, and the Xing table of contents (0: none). */
const struct MP3Header *sf_mp3_first(void);
/* MP3: to about ms (from the audio's byte length and the song's length in
 * ms, or the Xing table); the next frame read is there. Returns the time
 * (ms) of the frame found, or < 0. */
int32_t sf_mp3_seek(uint32_t ms, uint32_t length_ms);
/* GAC: the header, the next block (1: data, its frames), 0 at the end. */
const struct GacInfo *sf_gac(void);
int sf_gac_next(uint8_t **block, unsigned *frames);
/* GAC: to frame target (the block that holds it); *first: that block's
 * first frame. */
int sf_gac_seek(uint32_t target, uint32_t *first);
#endif
