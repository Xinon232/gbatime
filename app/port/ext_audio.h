/* halimj, 2026. GPL-3.0-or-later with the additional permission described in NOTICES.md (linking with the Helix MP3 and AAC decoders).
 * gbatime on the 3DS: the alarm sound formats beyond MP3 and GAC (gbamp3's
 * ext_audio.h, decoding only; docs/NDS_PORT_PLAN.md in gbamp3): FLAC, WAV,
 * OGG Vorbis, Opus, AAC (.m4a, .aac ADTS). Built with GBT_FORMATS
 * (3ds/Makefile). Decoded to 16-bit stereo at the file's own rate
 * (ext_dec.c: dr_flac, dr_wav, stb_vorbis, opusfile, Helix AAC). */
#pragma once
#include <stdint.h>

enum {FORMAT_FLAC=3,FORMAT_WAV=4,FORMAT_VORBIS=5,FORMAT_OPUS=6,FORMAT_AAC=7,FORMAT_M4A=8};

/* The format by the file name's extension: 0 (MP3, GAC, other), or FORMAT_*. */
unsigned ext_kind(const char *name);

/* Decoding: one file at a time. Paths as the app's ("/gbatime/..."). */
int ext_open(const char *path, unsigned kind);   /* 0 ok */
unsigned ext_rate(void);                         /* output samples per second */
/* Up to `frames` stereo frames (interleaved 16-bit; mono doubled, more
 * channels mixed down). 0 at the end, -1 on an error. */
int ext_read(int16_t *out, unsigned frames);
int ext_seek_ms(uint32_t ms);
void ext_close(void);
