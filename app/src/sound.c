/* halimj, 2026. GPL-3.0-or-later.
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
#include "gbmp3.h"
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
static uint8_t arena[GBMP3_ARENA] __attribute__((aligned(8)));
static int16_t pcm[2304] __attribute__((aligned(4)));
#ifndef GBT_PORT
static uint8_t huff[GBMP3_HUFF_BYTES] __attribute__((aligned(4)));   /* (faster than ROM) */
#endif
static uint8_t fbuf[SF_BUFFER] __attribute__((aligned(4)));
static gbv_smp oa[OUT_MAX] __attribute__((aligned(4))), ob[OUT_MAX] __attribute__((aligned(4)));
#ifdef GBT_PORT
static int16_t pcm_l[1152], pcm_r[1152];
static gbv_smp ta[OUT_MAX], tb[OUT_MAX];
#endif

/* ---- state ---- */
static unsigned kind, reload, have_block, discard;
static uint32_t wr_abs;
static int32_t err9;
static int gain = 512;
static unsigned lr;                    /* the DS and 3DS: a stereo GB3 file */
static struct song_rs rs;
#ifdef GBT_PORT
static struct song_rs rs_r;
static unsigned rate;                  /* samples a second out: the file's own */
static int32_t err_r;
/* The rate a sound plays at: its own (the sound hardware takes 8 to 48 kHz). */
static unsigned own_rate(unsigned r) { return r < 8000 ? r ? 8000 : 44100 : r > 48000 ? 48000 : r; }
static void rate_is(unsigned r) { rate = own_rate(r); reload = AUDIO_HZ(rate); }
/* pcm_l / pcm_r (fr samples at step / scale of the output's rate) into oa / ob:
 * left and right, 16 bits. */
static unsigned stereo_rs(unsigned fr, uint32_t step) {
  rs.step = rs_r.step = step; rs.scale = rs_r.scale = rate; rs.shift = rs_r.shift = 1; rs.gain = rs_r.gain = gain; rs.err = rs_r.err = 0;
  unsigned n = song_resample(&rs, pcm_l, fr, oa, ob, OUT_MAX);
  song_resample(&rs_r, pcm_r, fr, ta, tb, OUT_MAX);
  for (unsigned i = 0; i < n; i++) { oa[i] = (gbv_smp)(oa[i] + ob[i]); ob[i] = (gbv_smp)(ta[i] + tb[i]); }
  return n;
}
#endif
static struct gbv_gacblk gb;
static char path[sizeof ROOT + SOUND_NAME + 1];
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
#ifdef GBT_PORT
  gbmp3_init(arena, GBMP3_FULL);
  memset(&rs_r, 0, sizeof rs_r);
#else
  gbmp3_huff_at(huff);
  gbmp3_init(arena, GBMP3_MONO);
#endif
  STATS->song_mp3_mode = GBMP3_MONO;
  STATS->song_arena = GBMP3_ARENA;
  memset(&rs, 0, sizeof rs);
  discard = 0;
}

/* The file from its start again: 0, or -1. */
static int rewind_file(void) {
#ifdef GBT_FORMATS
  if (kind == SND_EXT) { ext_close(); if (ext_open(path, ext_kind(path))) return -1; memset(&rs, 0, sizeof rs); memset(&rs_r, 0, sizeof rs_r); return 0; }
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
#ifdef GBT_PORT
    if (lr) { int32_t e[2] = {err9, err_r}; n = gbv_gacblk_units_lr(&gb, 16, oa, ob, gain, e); err9 = e[0]; err_r = e[1]; } else
#endif
    n = gbv_gacblk_units(&gb, 16, oa, ob, gain, &err9);
    if (!gb.left) { have_block = 0; gb.skip = 0; }
    s->song_frames++;
#ifdef GBT_FORMATS
  } else if (kind == SND_EXT) {                       /* the 3DS: FLAC, WAV, OGG, Opus, AAC at their rate, mixed to mono */
    static int16_t ib[1152 * 2];
    int fr = ext_read(ib, 1152);
    if (fr <= 0) return fr;
    for (int i = 0; i < fr; i++) { pcm_l[i] = ib[2 * i]; pcm_r[i] = ib[2 * i + 1]; }
    n = stereo_rs((unsigned)fr, ext_rate());
    s->song_frames++;
#endif
  } else {
    uint8_t *f;
    unsigned bytes;
    int r = rom_start ? rom_mp3_next(&f, &bytes) : sf_mp3_next(&f, &bytes);
    if (r <= 0) return r;
    struct GbMp3Info fi;
    int e = gbmp3_decode(f, (int)bytes, pcm, &fi);
    s->song_frames++;
    if (e == GBMP3_BAD_HEADER) { if (discard) discard--; else s->song_errors++; return 1; }
    if (e) {                       /* a cut start or a damaged frame: silence for its time */
      memset(pcm, 0, (unsigned)fi.samples * 2u);
      if (discard) discard--; else s->song_errors++;
    } else discard = 0;
#ifdef GBT_PORT
    unsigned ch = (unsigned)fi.channels, fr = (unsigned)fi.samples / ch;   /* (a mono file: the same on both sides) */
    for (unsigned i = 0; i < fr; i++) { pcm_l[i] = pcm[i * ch]; pcm_r[i] = pcm[i * ch + ch - 1]; }
    n = stereo_rs(fr, (uint32_t)fi.rate);
#else
    uint32_t step = (uint32_t)fi.rate, scale = 32768u * (uint32_t)fi.rate_div;
    unsigned sh = 1;
    while ((32768u << (sh - 1)) < scale) sh++;
    rs.step = step;
    rs.scale = scale;
    rs.shift = sh;
    rs.gain = gain;
    rs.err = err9;
    n = song_resample(&rs, pcm, (unsigned)fi.samples, oa, ob, OUT_MAX);
    err9 = rs.err;
#endif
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
}

static int fell_back;                  /* the file could not play: Motivation instead */
static int start_rom(const uint8_t *a, const uint8_t *b) {
  if (!mp3_header(a, &rom_first)) return 0;
  rom_start = rom_p = a;
  rom_end = b;
  kind = SND_MP3;
  reload = 512;
#ifdef GBT_PORT
  lr = 1;
  rate_is(rom_first.rate);
#endif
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

static void play(void) {
#ifdef GBT_PORT
  audio_set_stereo(lr);
#endif
  audio_start(reload);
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
  if (!audio_running() && audio_queued() >= FILL_TARGET - 1024) play();   /* (a full buffer first: an MP3 frame takes 1.4 refreshes) */
}

/* At most about half a refresh of work (two when the sound runs short), so
 * the screen and the keys go on while it decodes. */
void sound_pump(void) {
  if (!kind) return;
  uint32_t t0 = cycles(), budget = audio_queued() < 2048 ? 2 * CYCLES_PER_REFRESH : CYCLES_PER_REFRESH / 2;
  unsigned guard = 0;
  while (audio_queued() < FILL_TARGET && guard++ < 64 && cycles() - t0 < budget) sound_pump_one();
  if (!audio_running() && audio_queued() >= FILL_TARGET - 1024) play();
}

int sound_idle(void) {
  if (!kind || audio_queued() >= FILL_TARGET) return 0;
  sound_pump_one();
  return 1;
}

unsigned sound_start(const char *name) {
  sound_stop();
  err9 = 0;
  lr = 0;
#ifdef GBT_PORT
  err_r = 0;
#endif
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
#ifdef GBT_FORMATS
    if (k == SONG_EXT) {
      if (ext_open(path, ext_kind(path)) == 0) {
        kind = SND_EXT;
        rate_is(ext_rate());
        lr = 1;
        memset(&rs, 0, sizeof rs);
      } else STATS->snd_errors++;
    } else
#endif
    if (sf_open(path, k, fbuf) == 0) {
      if (k == SONG_GAC) {
        kind = SND_GAC;
        reload = sf_gac()->rate == 44151 ? 380 : 512;
#ifdef GBT_PORT
        lr = sf_gac()->channels == 2;
#endif
        have_block = 0;
        gb.skip = 0;
        iwov_use(IWOV_GAC);
      } else {
        kind = SND_MP3;
        reload = 512;
#ifdef GBT_PORT
        lr = 1;
        rate_is(sf_mp3_first() ? sf_mp3_first()->rate : 44100);
#endif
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
