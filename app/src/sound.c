/* halimj, 2026. GPL-3.0-or-later with the additional permission described in NOTICES.md (linking with the Helix MP3 decoder).
 * The alarm sound (sound.h), after gbavideo's song.c: the same decoders
 * and 9-bit output, without the player's screen and keys. */
#include <string.h>
#include "sound.h"
#include "audio.h"
#include "boost.h"
#include "ff.h"
#include "gbv_gac.h"
#include "hw.h"
#include "iwov.h"
#include "mp3dec.h"
#include "save.h"
#include "song_rs.h"
#include "songfile.h"
#include "stats.h"
#ifdef GBT_FORMATS
#include "ext_audio.h"
#endif
#ifdef GBT_PORT
#define SOUNDBIAS(v) ((void)0)        /* (the GBA's sound bias register: not on the DS and 3DS) */
#else
#define SOUNDBIAS(v) (R16(0x04000088) = (uint16_t)(v))
#endif

#define FILL_TARGET 8192u        /* samples ahead (0.25 s at 32768 Hz) */
#define OUT_MAX 4096u
/* the gain: Settings, Volume boost (Off, +3, +6 (default), +9 dB), with
 * gbamp3's soft limiter (boost.h) */
static unsigned boost_level = 2;
void sound_boost(unsigned level) { boost_level = level < BOOST_LEVELS ? level : 2; }
#define GAIN ((int)boost_gains[boost_level])

/* the built-in music (default_alarm.S). 6.0: Motivation ("", the default;
 * saves from before may say "*wake") and Morning; the old synthesized alarm
 * is gone, Motivation also plays when a file cannot. */
extern const uint8_t music_morning[], music_morning_end[], music_wake[], music_wake_end[];
const char *const sound_builtin[SOUND_BUILTINS] = {"", "*morning"};
static const char *const builtin_titles[SOUND_BUILTINS] = {"Motivation", "Morning"};

const char *sound_title(const char *name) {
  for (unsigned i = 0; i < SOUND_BUILTINS; i++)
    if (!strcmp(name, sound_builtin[i])) return builtin_titles[i];
  return name[0] == '*' ? builtin_titles[0] : name;
}

/* gbv_gac.c's limiter curve (gbavideo had it in the video overlay) */
const int16_t boost_curve[257] = BOOST_CURVE;

/* ---- memory (EWRAM) ---- */
#define ARENA_BYTES 24576u
#define huffTable xmp3_huffTable
extern const unsigned short huffTable[];
extern const unsigned short *huffTablePtr;
#define HUFF_BYTES 8484u
static uint8_t arena[ARENA_BYTES] __attribute__((aligned(8)));
static int16_t pcm[2304] __attribute__((aligned(4)));
static uint16_t huff[(HUFF_BYTES + 1) / 2] __attribute__((aligned(4)));
static uint8_t fbuf[SF_BUFFER] __attribute__((aligned(4)));
static gbv_smp oa[OUT_MAX] __attribute__((aligned(4))), ob[OUT_MAX] __attribute__((aligned(4)));
static unsigned arena_used;

void *helix_malloc(int n) {
  unsigned k = ((unsigned)n + 7) & ~7u;
  if (n <= 0 || k > ARENA_BYTES - arena_used) return 0;
  void *p = arena + arena_used;
  arena_used += k;
  if (arena_used > STATS->song_arena) STATS->song_arena = arena_used;
  return p;
}
void helix_free(void *p) { (void)p; }

/* ---- state ---- */
static unsigned kind, reload, have_block, discard;
static uint32_t wr_abs;
static int32_t err9;
static HMP3Decoder dec;
static struct song_rs rs;
static struct gbv_gacblk gb;
static char path[sizeof ROOT + SOUND_NAME + 1];
static int gain = 512;
/* built-in music: MP3 frames in the ROM */
static const uint8_t *rom_start, *rom_p, *rom_end;
static struct MP3Header rom_first;

static int rom_mp3_next(uint8_t **f, unsigned *bytes) {
  while (rom_p + 4 <= rom_end) {
    struct MP3Header h;
    if (mp3_header(rom_p, &h) && rom_p + h.bytes <= rom_end) {
      *f = (uint8_t *)rom_p;
      *bytes = h.bytes;
      rom_p += h.bytes;
      return 1;
    }
    rom_p++;                                         /* (resync) */
  }
  return 0;
}

static void decoder_start(void) {
  arena_used = 0;
  dec = MP3InitDecoder();
  const struct MP3Header *h = rom_start ? &rom_first : sf_mp3_first();
  /* All bands only where the decoder keeps headroom for the loop's restart
   * (measured, 44.1 kHz: mono 192 kbps 84 %, stereo 128 kbps 92 % of the CPU). */
  unsigned hq = h && h->rate >= 32000 && h->bitrate <= 192000 && (h->channels == 1 || h->rate <= 32000);
  STATS->song_mp3_mode = 1u + hq;
  if (dec) MP3SetOutputMode(dec, (int)(1u + hq));
  memset(&rs, 0, sizeof rs);
  discard = 0;
}

/* The file from its start again: 0, or -1. */
static int rewind_file(void) {
#ifdef GBT_FORMATS
  if (kind == SND_EXT) { ext_close(); if (ext_open(path, ext_kind(path))) return -1; memset(&rs, 0, sizeof rs); return 0; }
#endif
  if (kind == SND_GAC) {
    uint32_t f0;
    if (sf_gac_seek(0, &f0) < 0) return -1;
    have_block = 0;
    gb.skip = 0;
    return 0;
  }
  if (rom_start) rom_p = rom_start;
  else if (sf_open(path, SONG_MP3, fbuf) < 0) return -1;
  decoder_start();
  return 0;
}


/* One piece: 1, 0 at the end, -1 an error. */
static int decode_one(void);
static int decode_step(void) {
  uint32_t t0 = cycles();
  int r = decode_one();
  uint32_t c = cycles() - t0;
  STATS->song_cycles += c;
  if (c > STATS->song_cycles_max) STATS->song_cycles_max = c;
  return r;
}

static int decode_one(void) {
  volatile struct gbv_stats *s = STATS;
  unsigned n = 0;
  if (kind == SND_GAC) {
    if (!have_block) {
      uint8_t *b;
      unsigned frames;
      int r = sf_gac_next(&b, &frames);
      if (r <= 0) return r;
      gbv_gacblk_begin(&gb, b, sf_gac()->channels, frames, gb.skip);
      have_block = 1;
    }
    n = gbv_gacblk_units(&gb, 16, oa, ob, gain, &err9);
    if (!gb.left) { have_block = 0; gb.skip = 0; }
    s->song_frames++;
#ifdef GBT_FORMATS
  } else if (kind == SND_EXT) {                       /* the 3DS: FLAC, WAV, OGG, Opus, AAC at their rate, mixed to mono */
    static int16_t ib[1152 * 2], mono[1152];
    int fr = ext_read(ib, 1152);
    if (fr <= 0) return fr;
    for (int i = 0; i < fr; i++) mono[i] = (int16_t)((ib[2 * i] + ib[2 * i + 1]) >> 1);
    rs.step = ext_rate();
    rs.scale = reload == 380 ? 44151u : 32768u;
    rs.shift = 1;
    rs.gain = gain;
    rs.err = err9;
    n = song_resample(&rs, mono, (unsigned)fr, oa, ob, OUT_MAX);
    err9 = rs.err;
    s->song_frames++;
#endif
  } else {
    uint8_t *f;
    unsigned bytes;
    int r = rom_start ? rom_mp3_next(&f, &bytes) : sf_mp3_next(&f, &bytes);
    if (r <= 0) return r;
    if (!dec) return -1;
    unsigned char *in = f;
    int left = (int)bytes;
    int e = MP3Decode(dec, &in, &left, pcm, 0);
    s->song_frames++;
    if (e) { if (discard) discard--; else s->song_errors++; return 1; }
    MP3FrameInfo fi;
    MP3GetLastFrameInfo(dec, &fi);
    if (fi.outputSamps <= 0 || fi.nChans != 1 || fi.outputRateDen <= 0) { s->song_errors++; return 1; }
    uint32_t step = (uint32_t)fi.samprate, scale = 32768u * (uint32_t)fi.outputRateDen;
    if (step < 2000 || step > 144000 || (scale & (scale - 1))) { s->song_errors++; return 1; }
    unsigned sh = 1;
    while ((32768u << (sh - 1)) < scale) sh++;
    rs.step = step;
    rs.scale = scale;
    rs.shift = sh;
    rs.gain = gain;
    rs.err = err9;
    n = song_resample(&rs, pcm, (unsigned)fi.outputSamps, oa, ob, OUT_MAX);
    err9 = rs.err;
  }
  if (n) audio_push(oa, ob, n, wr_abs += n);
  return 1;
}

static void close_file(void) {
  if ((kind == SND_MP3 && !rom_start) || kind == SND_GAC) sf_close();
#ifdef GBT_FORMATS
  if (kind == SND_EXT) ext_close();
#endif
  rom_start = 0;
  huffTablePtr = huffTable;
}

static int fell_back;                  /* the file could not play: Motivation instead */
static int start_rom(const uint8_t *a, const uint8_t *b) {
  if (!mp3_header(a, &rom_first)) return 0;
  rom_start = rom_p = a;
  rom_end = b;
  memcpy(huff, huffTable, HUFF_BYTES);
  huffTablePtr = huff;
  kind = SND_MP3;
  reload = 512;
  iwov_use(IWOV_MP3);
  decoder_start();
  return 1;
}
static void use_default(void) {
  int was_wake = rom_start == music_wake;
  close_file();
  audio_stop();
  wr_abs = 0;
  audio_reset(0);
  SOUNDBIAS(0x0200);
  kind = SND_NONE;
  gain = GAIN;
  fell_back = 1;
  if (!was_wake) start_rom(music_wake, music_wake_end);   /* (Motivation itself failing: silence, no loop) */
  STATS->snd_kind = kind;
}

static unsigned loops_empty;           /* ends in a row that gave no sound (an empty file) */

/* One piece (the loop's body below). */
static void sound_pump_one(void) {
  int r = decode_step();
  if (r > 0) { loops_empty = 0; }
  else if (r < 0) { STATS->snd_errors++; use_default(); }
  else {
    STATS->ring_loops++;
    if (++loops_empty > 2 || rewind_file() < 0) { STATS->snd_errors++; use_default(); }
  }
  if (!audio_running() && audio_queued() >= FILL_TARGET - 1024) audio_start(reload);   /* (a full buffer first: an MP3 frame takes 1.4 refreshes) */
}

/* At most about half a refresh of work (two when the sound runs short), so
 * the screen and the keys go on while it decodes. */
void sound_pump(void) {
  if (!kind) return;
  uint32_t t0 = cycles(), budget = audio_queued() < 2048 ? 2 * CYCLES_PER_REFRESH : CYCLES_PER_REFRESH / 2;
  unsigned guard = 0;
  while (audio_queued() < FILL_TARGET && guard++ < 64 && cycles() - t0 < budget) sound_pump_one();
  if (!audio_running() && audio_queued() >= FILL_TARGET - 1024) audio_start(reload);
}

int sound_idle(void) {
  if (!kind || audio_queued() >= FILL_TARGET) return 0;
  sound_pump_one();
  return 1;
}

unsigned sound_start(const char *name) {
  sound_stop();
  err9 = 0;
  wr_abs = 0;
  loops_empty = 0;
  audio_reset(0);
  kind = SND_NONE;
  gain = GAIN;
  rom_start = 0;
  fell_back = 0;
  unsigned k = name && name[0] && name[0] != '*' ? sf_kind_of(name) : SONG_NONE;
  if (!name || !name[0] || name[0] == '*')            /* built-in music: Morning, else Motivation */
    start_rom(name && !strcmp(name, sound_builtin[1]) ? music_morning : music_wake,
              name && !strcmp(name, sound_builtin[1]) ? music_morning_end : music_wake_end);
  if (k != SONG_NONE && strlen(name) < SOUND_NAME) {
    strcpy(path, ROOT "/");
    strcat(path, name);
    memcpy(huff, huffTable, HUFF_BYTES);          /* (EWRAM: faster than ROM) */
    huffTablePtr = huff;
#ifdef GBT_FORMATS
    if (k == SONG_EXT) {
      if (ext_open(path, ext_kind(path)) == 0) {
        kind = SND_EXT;
        reload = ext_rate() >= 44100 ? 380 : 512;  /* 44.1 / 48 kHz files at 44151 Hz, others at 32768 Hz */
        memset(&rs, 0, sizeof rs);
      } else STATS->snd_errors++;
    } else
#endif
    if (sf_open(path, k, fbuf) == 0) {
      if (k == SONG_GAC) {
        kind = SND_GAC;
        reload = sf_gac()->rate == 44151 ? 380 : 512;
        have_block = 0;
        gb.skip = 0;
        iwov_use(IWOV_GAC);
      } else {
        kind = SND_MP3;
        reload = 512;
        iwov_use(IWOV_MP3);
        decoder_start();
      }
    } else {
      sf_close();
      STATS->snd_errors++;
    }
  }
  if (!kind) use_default();
  STATS->snd_kind = kind;
  SOUNDBIAS(reload == 380 ? 0x4200 : 0x0200);
  sound_pump();
  return fell_back ? SND_DEFAULT : kind;
}

void sound_stop(void) {
  if (!kind) return;
  audio_stop();
  close_file();
  kind = SND_NONE;
  STATS->snd_kind = 0;
  SOUNDBIAS(0x0200);
}

unsigned sound_kind(void) { return kind; }
