/* Halim Jarrar, 2026. GPL-3.0-or-later with the additional permission described in NOTICES.md (linking with the Helix MP3 decoder).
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

#define FILL_TARGET 8192u        /* samples ahead (0.25 s at 32768 Hz) */
#define OUT_MAX 4096u
/* the gain: Settings, Volume boost (Off, +3, +6 (default), +9 dB), with
 * gbamp3's soft limiter (boost.h) */
static unsigned boost_level = 2;
void sound_boost(unsigned level) { boost_level = level < BOOST_LEVELS ? level : 2; }
#define GAIN ((int)boost_gains[boost_level])

/* the built-in alarm (default_alarm.S): 9-bit halves a[], then b[], 32768 Hz */
extern const int8_t default_alarm[];
extern const uint32_t default_alarm_len;

/* the built-in music (default_alarm.S) */
extern const uint8_t music_morning[], music_morning_end[], music_wake[], music_wake_end[];
const char *const sound_builtin[SOUND_BUILTINS] = {"", "*morning", "*wake"};
static const char *const builtin_titles[SOUND_BUILTINS] = {"Built-in alarm", "Good Morning (music)", "Motivation To Wake Up (music)"};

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
static int8_t oa[OUT_MAX] __attribute__((aligned(4))), ob[OUT_MAX] __attribute__((aligned(4)));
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
static uint32_t wr_abs, def_pos;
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

/* The built-in alarm's 9-bit samples (halves a, b) with the gain and the
 * limiter, to 9 bits again, noise shaped: returns the error carried on
 * (ARM in IWRAM: ten times faster than from ROM). */
IWRAM_CODE static int32_t boost9(const int8_t *a, const int8_t *b, unsigned n, int8_t *oa, int8_t *ob, int g, int32_t e) {
  for (unsigned i = 0; i < n; i++) {
    int y = boost_apply(((int)a[i] + b[i]) * 128, g) + e;
    if (y > 32511) y = 32511;
    else if (y < -32768) y = -32768;
    int q = (y + 64) >> 7;
    e = y - (q << 7);
    oa[i] = (int8_t)(q >> 1);
    ob[i] = (int8_t)(q - (q >> 1));
  }
  return e;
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
  if (kind == SND_DEFAULT) {
    uint32_t len = default_alarm_len;
    n = len - def_pos < 1024u ? len - def_pos : 1024u;
    if (!n) return 0;
    const int8_t *a = default_alarm + def_pos, *b = default_alarm + len + def_pos;
    if (gain != 256) {                               /* the 9-bit samples through the boost (noise shaped again) */
      err9 = boost9(a, b, n, oa, ob, gain, err9);
      a = oa;
      b = ob;
    }
    audio_push(a, b, n, wr_abs += n);
    def_pos += n;
    return 1;
  }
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
  rom_start = 0;
  huffTablePtr = huffTable;
}

static void use_default(void) {
  close_file();
  audio_stop();
  wr_abs = 0;
  audio_reset(0);
  R16(0x04000088) = 0x0200;
  kind = SND_DEFAULT;
  gain = GAIN;
  reload = 512;
  def_pos = 0;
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
    if (kind == SND_DEFAULT) def_pos = 0;
    else if (++loops_empty > 2 || rewind_file() < 0) { STATS->snd_errors++; use_default(); }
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
  unsigned k = name && name[0] && name[0] != '*' ? sf_kind_of(name) : SONG_NONE;
  if (name && name[0] == '*') {                     /* built-in music */
    const uint8_t *a = 0, *b = 0;
    if (!strcmp(name, sound_builtin[1])) { a = music_morning; b = music_morning_end; }
    if (!strcmp(name, sound_builtin[2])) { a = music_wake; b = music_wake_end; }
    if (a && mp3_header(a, &rom_first)) {
      rom_start = rom_p = a;
      rom_end = b;
      memcpy(huff, huffTable, HUFF_BYTES);
      huffTablePtr = huff;
      kind = SND_MP3;
      reload = 512;
      iwov_use(IWOV_MP3);
      decoder_start();
    }
  }
  if (k != SONG_NONE && strlen(name) < SOUND_NAME) {
    strcpy(path, ROOT "/");
    strcat(path, name);
    memcpy(huff, huffTable, HUFF_BYTES);          /* (EWRAM: faster than ROM) */
    huffTablePtr = huff;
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
  R16(0x04000088) = (uint16_t)(reload == 380 ? 0x4200 : 0x0200);
  sound_pump();
  return kind;
}

void sound_stop(void) {
  if (!kind) return;
  audio_stop();
  close_file();
  kind = SND_NONE;
  STATS->snd_kind = 0;
  R16(0x04000088) = 0x0200;
}

unsigned sound_kind(void) { return kind; }
