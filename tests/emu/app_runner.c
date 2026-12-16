/* halimj, 2026. GPL-3.0-or-later.
 * mGBA runner for gbatime (after gbavideo's) on one of gbaSD's cart models
 * (gbasd/tests/models): SuperCard SD by default, -DEZFO_MODEL: EZ-Flash
 * Omega (EZFO_IRQ_HOOK=1: its in-game IRQ hook), -DEDGBA_MODEL: EverDrive
 * GBA. SD_IMAGE is the card. After the Phase 0 runner (runner.c).
 *
 *   app_runner ROM [MAX_FRAMES]
 *
 * Presses keys from a script, runs until the app's state (app/src/stats.h)
 * reaches STOP, then prints the state as JSON (one object): the counters,
 * the seek log, the key events with what the app showed then, and the
 * samples the sound FIFO had to play while empty. TEST ONLY, not hardware
 * proof.
 *
 * Env:
 *  KEYS   "EVENT;EVENT..." with EVENT = TRIGGER:KEYS[:HOLD]. TRIGGER: pN
 *         (the Nth time the file picker is shown, N from 1), sN (the shown
 *         frame is N or more, while playing), eN (emulated refresh N), +N (N
 *         refreshes after the previous event), E (the video has ended), wN
 *         (UI screen N is up, stats.h SCR_*), qN (state N).
 *         KEYS: A, B, SELECT, START, RIGHT, LEFT, UP, DOWN, R, L joined by
 *         '+' (none: no key); SHOT also saves the screen as
 *         SHOTS/ui-EE.ppm (EE: the event's number) when the event fires.
 *         HOLD: refreshes to hold (default 2). Default "p1:A".
 *  STOP   ended (default) | picker (back in the picker after playing) |
 *         error (ERROR or FILE_ERROR) | events (the last event fired, 30
 *         refreshes later) | none (MAX_FRAMES).
 *  Stop (BIOS SWI 3): mGBA only calls the frontend's sleep callback, so the
 *  runner stops the CPU as the hardware does (gbareader's ui_runner): halted
 *  until an enabled interrupt (the keypad's) comes. "stop_calls" counts them,
 *  "stopped_frames" the refreshes the CPU spent stopped.
 *  SHOTS  DIR: saves the screen as DIR/frame-NNNNN.ppm (the video frame)
 *         once per frame shown, at the first refresh that showed only it;
 *         SHOT_MAX (default 64), SHOT_FROM (first frame).
 *  BURST N: after each SHOT, the next N refreshes too (SHOTS/burst-EE-NNN.ppm),
 *         to see every picture shown (gbatime: no half-drawn screen).
 *  NO_OBJ 1: sprites (the overlay) are not drawn in the screenshots.
 *  SOUND_LOG FILE: every sample DirectSound A and B play (one signed 16-bit
 *         value a + b per timer 0 overflow while A is routed: what is heard;
 *         2.0's 9-bit sound).
 *  FRAME_LOG FILE: per refresh, the samples played so far (uint32) and the
 *         screen's mean brightness (uint8, every 8th pixel): with SOUND_LOG
 *         the offset between a picture and its sound as seen and heard.
 *  SUB_LOG FILE: per refresh, the subtitle on screen (uint8: sprites shown),
 *         its first cue (uint16, 0xFFFF none), the picture shown (uint32)
 *         and the pictures late so far (uint32). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <mgba/core/core.h>
#include <mgba/core/config.h>
#include <mgba/core/timing.h>
#include <mgba/internal/gba/gba.h>
#include <mgba/internal/gba/cart/gpio.h>
#include <mgba-util/vfs.h>
#ifdef EZFO_MODEL
#include "../../gbasd/tests/models/ezfo_model.h"
#define MODEL_NAME "omega"
#elif defined(EDGBA_MODEL)
#include "../../gbasd/tests/models/edgba_model.h"
#define MODEL_NAME "everdrive"
#else
#include "../../gbasd/tests/models/scsd_model.h"
#define MODEL_NAME "supercard"
#endif
#include "../../app/src/stats.h"

static struct mCore *core;
static unsigned stop_calls;
static void stop_cpu(void *context) {
  struct GBA *g = context;
  stop_calls++;
  g->cpu->halted = 1;
  g->cpu->nextEvent = g->cpu->cycles;
}
static void no_log(struct mLogger *l, int category, enum mLogLevel level, const char *format, va_list args) {
  (void)l; (void)category; (void)level; (void)format; (void)args;
}
static struct mLogger null_logger = {.log = no_log};
static unsigned fifo_starved, fifo_starved_playing;
static int playing_now;
static void (*timer0_original)(struct mTiming *, void *, uint32_t);
static int fifo_empty(const struct GBAAudioFIFO *c) { return !c->internalRemaining && c->fifoWrite == c->fifoRead; }
/* gbamp3's check: a timer 0 overflow while DirectSound A is routed and its
 * FIFO is empty is a sample the program failed to supply. */
static FILE *sound_log, *frame_log, *sub_log;
static uint32_t sound_count;
static void timer0_observe(struct mTiming *t, void *ctx, uint32_t late) {
  struct GBA *g = ctx;
  int routed = g->audio.enable && !g->audio.chATimer && (g->audio.chALeft || g->audio.chARight);
  if (routed && fifo_empty(&g->audio.chA)) {
    fifo_starved++;
    if (playing_now) fifo_starved_playing++;
  }
  if (sound_log && routed) {
    /* the sample this overflow plays: the rest of the word being played, else the FIFO's next word */
    const struct GBAAudioFIFO *c = &g->audio.chA, *cb = &g->audio.chB;
    int8_t v = c->internalRemaining ? (int8_t)c->internalSample : fifo_empty(c) ? 0 : (int8_t)c->fifo[c->fifoRead];
    int8_t vb = cb->internalRemaining ? (int8_t)cb->internalSample : fifo_empty(cb) ? 0 : (int8_t)cb->fifo[cb->fifoRead];
    int16_t sum = (int16_t)(v + vb);
    fwrite(&sum, 2, 1, sound_log);
    sound_count++;
  }
  timer0_original(t, ctx, late);
}

static uint32_t rd32(uint32_t off) { return core->busRead32(core, GBV_STATS_ADDR + off); }
#define F(f) rd32(offsetof(struct gbv_stats, f))

static void shot(const char *dir, unsigned frame, const color_t *p) {
  char path[1024];
  snprintf(path, sizeof path, "%s/frame-%05u.ppm", dir, frame);
  FILE *f = fopen(path, "wb");
  if (!f) return;
  fprintf(f, "P6\n240 160\n255\n");
  for (int i = 0; i < 240 * 160; i++) {
    unsigned char q[3] = {p[i] & 255, (p[i] >> 8) & 255, (p[i] >> 16) & 255};
    fwrite(q, 1, 3, f);
  }
  fclose(f);
}

struct event { char trig; long n; uint32_t keys; unsigned hold; int shot; };
static struct event ev[64];
static unsigned nev;

static uint32_t key_bits(const char *s) {
  static const char *const names[] = {"A", "B", "SELECT", "START", "RIGHT", "LEFT", "UP", "DOWN", "R", "L"};
  uint32_t k = 0;
  char buf[128];
  snprintf(buf, sizeof buf, "%s", s);
  for (char *t = strtok(buf, "+"); t; t = strtok(0, "+")) {
    for (unsigned i = 0; i < 10; i++)
      if (!strcmp(t, names[i])) k |= 1u << i;
    if (!strcmp(t, "SHOT")) k |= 1u << 31;
  }
  return k;
}

static void parse_keys(const char *s) {
  char buf[4096];
  snprintf(buf, sizeof buf, "%s", s);
  char *save = 0;
  for (char *e = strtok_r(buf, ";", &save); e && nev < 64; e = strtok_r(0, ";", &save)) {
    struct event *v = &ev[nev++];
    char keys[128] = "", *c1 = strchr(e, ':');
    if (!c1) { nev--; continue; }
    *c1 = 0;
    v->trig = e[0];
    v->n = strtol(e + 1, 0, 0);
    char *c2 = strchr(c1 + 1, ':');
    if (c2) { *c2 = 0; v->hold = (unsigned)strtoul(c2 + 1, 0, 0); } else v->hold = 2;
    snprintf(keys, sizeof keys, "%s", c1 + 1);
    v->keys = key_bits(keys);
    v->shot = (v->keys >> 31) & 1;
    v->keys &= 0x3FF;
  }
}

/* RTC=...: the cartridge GPIO port (0x080000C4..C9) goes to mGBA's clock. */
static void (*rtc_mgba_store16)(struct ARMCore *, uint32_t, int16_t, int *);
static void (*rtc_model_store16)(struct ARMCore *, uint32_t, int16_t, int *);
static uint32_t (*rtc_mgba_load16)(struct ARMCore *, uint32_t, int *);
static uint32_t (*rtc_model_load16)(struct ARMCore *, uint32_t, int *);
/* What the app sends to the clock, decoded from the pins (mGBA keeps no
   written time): bits on SCK rising while CS is high; the command byte
   highest bit first, data bytes lowest bit first. Last date/time write kept. */
static unsigned rtc_pins, rtc_nbits, rtc_cmd, rtc_cur, rtc_nbytes;
/* RTC_UNSET=1: the clock reports a lost power (never set) until the app
   writes its status or the date and time. */
static int rtc_unset = -1;
static uint8_t rtc_wbuf[7], rtc_written[7];
static void rtc_decode(unsigned p) {
  if ((p & 4) && !(rtc_pins & 4)) { rtc_nbits = 0; rtc_nbytes = 0; rtc_cmd = 0x100; rtc_cur = 0; }
  if ((p & 4) && (p & 1) && !(rtc_pins & 1)) {
    unsigned bit = (p >> 1) & 1;
    if (rtc_cmd == 0x100 || rtc_nbits < 8) {
      if (rtc_cmd == 0x100) rtc_cmd = 0;
      rtc_cmd = (rtc_cmd << 1) | bit;
      if (++rtc_nbits == 8) rtc_cur = 0;
    } else {
      rtc_cur |= bit << ((rtc_nbits - 8) & 7);
      if (((++rtc_nbits - 8) & 7) == 0) {
        if (rtc_cmd == 0x62 || rtc_cmd == 0x64) rtc_unset = 0;
        if (rtc_cmd == 0x64 && rtc_nbytes < 7) {
          rtc_wbuf[rtc_nbytes++] = (uint8_t)rtc_cur;
          if (rtc_nbytes == 7) memcpy(rtc_written, rtc_wbuf, 7);
        }
        rtc_cur = 0;
      }
    }
  }
  rtc_pins = p;
}
static void rtc_store16_hook(struct ARMCore *c, uint32_t a, int16_t v, int *cy) {
  if (a == 0x080000C4u) rtc_decode((uint16_t)v);
  if (a >= 0x080000C4u && a < 0x080000CAu) rtc_mgba_store16(c, a, v, cy);
  else rtc_model_store16(c, a, v, cy);
}
static uint32_t rtc_load16_hook(struct ARMCore *c, uint32_t a, int *cy) {
  if (rtc_unset < 0) rtc_unset = getenv("RTC_UNSET") != 0;
  if (a >= 0x080000C4u && a < 0x080000CAu) {
    uint32_t v = rtc_mgba_load16(c, a, cy);
    if (a == 0x080000C4u && rtc_unset && rtc_cmd == 0x63 && rtc_nbits == 16) v |= 2;   /* status bit 7: power lost */
    return v;
  }
  return rtc_model_load16(c, a, cy);
}

static uint64_t prof_hist[0x8801];
static const char *prof;
int main(int argc, char **argv) {
  prof = getenv("PROF");
  if (argc < 2) return 2;
  unsigned max_frames = argc > 2 ? (unsigned)strtoul(argv[2], 0, 0) : 200000;
  const char *shots = getenv("SHOTS");
  unsigned shot_max = getenv("SHOT_MAX") ? (unsigned)strtoul(getenv("SHOT_MAX"), 0, 0) : 64;
  unsigned shot_from = getenv("SHOT_FROM") ? (unsigned)strtoul(getenv("SHOT_FROM"), 0, 0) : 0;
  unsigned burst_n = getenv("BURST") ? (unsigned)strtoul(getenv("BURST"), 0, 0) : 0, burst_left = 0, burst_ev = 0, burst_i = 0;
  const char *stop = getenv("STOP") ? getenv("STOP") : "ended";
  parse_keys(getenv("KEYS") ? getenv("KEYS") : "p1:A");
  mLogSetDefaultLogger(&null_logger);
  core = mCoreFind(argv[1]);
  if (!core || !core->init(core)) return 3;
  mCoreInitConfig(core, NULL);
  mCoreConfigSetIntValue(&core->config, "idleOptimization", 0);
  mCoreConfigSetIntValue(&core->config, "logLevel", 0);
  mCoreLoadForeignConfig(core, &core->config);
  static color_t pixels[240 * 160];
  core->setVideoBuffer(core, pixels, 240);
  struct VFile *v = VFileOpen(argv[1], O_RDONLY);
  if (!v || !core->loadROM(core, v)) return 4;
  core->reset(core);
  setenv("SD_ALLOW_INDEX_WRITES", "1", 0);
  struct ARMCore *cpu0 = ((struct GBA *)core->board)->cpu;
  rtc_mgba_store16 = cpu0->memory.store16;
  rtc_mgba_load16 = cpu0->memory.load16;
  model_install(core);
  model_stats = 0;
  if (getenv("RTC")) {                             /* RTC=unix seconds: the cart has a real-time clock starting there */
    struct GBA *gr = core->board;
    GBAHardwareInitRTC(&gr->memory.hw);
    core->rtc.override = RTC_FAKE_EPOCH;
    core->rtc.value = (int64_t)strtoll(getenv("RTC"), 0, 0) * 1000;
    /* the GPIO port to mGBA's clock, past the cart model (which takes every ROM write) */
    rtc_model_store16 = cpu0->memory.store16;
    rtc_model_load16 = cpu0->memory.load16;
    cpu0->memory.store16 = rtc_store16_hook;
    cpu0->memory.load16 = rtc_load16_hook;
  }
  struct GBA *g = core->board;
  if (getenv("NO_OBJ") && atoi(getenv("NO_OBJ"))) g->video.renderer->disableOBJ = true;
  struct mCoreCallbacks stop_cb;
  memset(&stop_cb, 0, sizeof stop_cb);
  stop_cb.context = core->board;
  stop_cb.sleep = stop_cpu;
  core->addCoreCallbacks(core, &stop_cb);
  unsigned stopped_frames = 0;
  if (getenv("SOUND_LOG")) sound_log = fopen(getenv("SOUND_LOG"), "wb");
  if (getenv("FRAME_LOG")) frame_log = fopen(getenv("FRAME_LOG"), "wb");
  if (getenv("SUB_LOG")) sub_log = fopen(getenv("SUB_LOG"), "wb");
  timer0_original = g->timers[0].event.callback;
  g->timers[0].event.callback = timer0_observe;
  unsigned frame = 0, shots_taken = 0, last_shown = ~0u, prev_shown = ~0u, picker_seen = 0, prev_state = ~0u, prev_played = ~0u;
  unsigned evi = 0, hold_left = 0, last_ev_frame = 0, played = 0;
  uint32_t keys = 0;
  int done = 0;
  static char log[65536];
  size_t lo = 0;
  while (frame < max_frames) {
    core->setKeys(core, hold_left ? keys : 0);
    if (hold_left) hold_left--;
    if (prof) {                                    /* PROF=FILE: cycles per 16-byte code block (a rough profile) */
      uint32_t f0 = core->frameCounter(core);
      while (core->frameCounter(core) == f0) {
        uint32_t pc = (uint32_t)g->cpu->gprs[15];
        int32_t t0 = mTimingCurrentTime(&g->timing);
        core->step(core);
        int32_t dt = mTimingCurrentTime(&g->timing) - t0;
        if (dt > 0 && dt < 100000) {
          unsigned b = (pc >> 24) == 3 ? (pc & 0x7fff) >> 4 : (pc >> 24) == 8 ? 0x800 + ((pc & 0x3ffff) >> 4) : (pc >> 24) == 2 ? 0x4800 + ((pc & 0x3ffff) >> 4) : 0x8800;
          prof_hist[b] += (uint64_t)dt;
        }
      }
    } else
    core->runFrame(core);
    frame++;
    if (g->cpu->halted && F(screen) == SCR_SLEEP) stopped_frames++;   /* asleep (no VBlank interrupt) */
    if (frame_log) {
      uint32_t sum = 0;
      for (int i = 0; i < 240 * 160; i += 8) sum += (pixels[i] & 255) + ((pixels[i] >> 8) & 255) + ((pixels[i] >> 16) & 255);
      uint8_t b = (uint8_t)(sum / (240 * 160 / 8 * 3));
      fwrite(&sound_count, 4, 1, frame_log);
      fputc(b, frame_log);
    }
    if (sub_log) {
      uint8_t rec[11];
      uint32_t shown = F(sub_shown), cue = F(sub_cue), pic = F(shown_frame), late = F(frames_late);
      rec[0] = (uint8_t)(shown != 0);
      rec[1] = (uint8_t)cue; rec[2] = (uint8_t)(cue >> 8);
      memcpy(rec + 3, &pic, 4);
      memcpy(rec + 7, &late, 4);
      fwrite(rec, 1, 11, sub_log);
    }
    uint32_t state = F(state);
    playing_now = state == ST_PLAYING;
    if (state == ST_PICKER && prev_state != ST_PICKER) picker_seen++;
    if (state == ST_PLAYING || state == ST_PAUSED || state == ST_SEEKING) played = 1;
    prev_state = state;
    uint32_t shown = F(shown_frame);
    if (burst_left && shots) {                       /* (the picture of this refresh) */
      char path[1024];
      snprintf(path, sizeof path, "%s/burst-%02u-%03u.ppm", shots, burst_ev, burst_i++);
      FILE *f = fopen(path, "wb");
      if (f) {
        fprintf(f, "P6\n240 160\n255\n");
        for (int i = 0; i < 240 * 160; i++) {
          unsigned char q[3] = {pixels[i] & 255, (pixels[i] >> 8) & 255, (pixels[i] >> 16) & 255};
          fwrite(q, 1, 3, f);
        }
        fclose(f);
      }
      burst_left--;
    }
    /* the next key event */
    if (evi < nev && !hold_left) {
      struct event *e = &ev[evi];
      int fire = 0;
      switch (e->trig) {
      case 'p': fire = state == ST_PICKER && picker_seen >= (unsigned)e->n; break;
      case 's': fire = (state == ST_PLAYING || state == ST_SEEKING || state == ST_PAUSED) && F(played_frames) && shown >= (uint32_t)e->n; break;
      case 'e': fire = frame >= (unsigned)e->n; break;
      case '+': fire = frame >= last_ev_frame + (unsigned)e->n; break;
      case 'E': fire = state == ST_ENDED; break;
      case 'w': fire = F(screen) == (uint32_t)e->n; break;
      case 'q': fire = state == (uint32_t)e->n; break;
      }
      if (fire) {
        keys = e->keys;
        hold_left = e->hold;
        last_ev_frame = frame;
        if (e->shot && shots) {
          burst_left = burst_n;
          burst_ev = evi;
          burst_i = 0;
          char path[1024];
          snprintf(path, sizeof path, "%s/ui-%02u.ppm", shots, evi);
          FILE *f = fopen(path, "wb");
          if (f) {
            fprintf(f, "P6\n240 160\n255\n");
            for (int i = 0; i < 240 * 160; i++) {
              unsigned char q[3] = {pixels[i] & 255, (pixels[i] >> 8) & 255, (pixels[i] >> 16) & 255};
              fwrite(q, 1, 3, f);
            }
            fclose(f);
          }
        }
        if (lo < sizeof log - 256)
          lo += (size_t)snprintf(log + lo, sizeof log - lo, "%s{\"i\":%u,\"emu\":%u,\"keys\":%u,\"state\":%u,\"shown\":%u,\"abs_rd_hint\":%u,\"vbl\":%u}",
                                 evi ? "," : "", evi, frame, keys, state, shown, F(shown_abs), F(vbl_now));
        evi++;
      }
    }
    /* a picture's shot: the refresh after the one it was shown in (shown
     * and the pictures shown counter both unchanged), not while the screen is off */
    uint32_t played_now = F(played_frames);
    int steady = played_now == prev_played;
    prev_played = played_now;
    if (shots && shots_taken < shot_max && (state == ST_PLAYING || state == ST_ENDED || state == ST_PAUSED) && !F(screen_off)) {
      uint32_t decoded = F(frames_decoded) && played_now;
      if (decoded && steady && shown == prev_shown && shown != last_shown && shown >= shot_from) {
        shot(shots, shown, pixels);
        shots_taken++;
        last_shown = shown;
      }
      prev_shown = decoded ? shown : ~0u;
    } else {
      prev_shown = ~0u;
    }
    int settled = evi >= nev && !hold_left && frame > last_ev_frame + 30;   /* the app saw the last key */
    if (!strcmp(stop, "ended") && state == ST_ENDED && settled) { done = 1; break; }
    if (!strcmp(stop, "picker") && state == ST_PICKER && played && settled) { done = 1; break; }
    if (!strcmp(stop, "events") && settled) { done = 1; break; }
    if (state == ST_ERROR || (!strcmp(stop, "error") && state == ST_FILE_ERROR)) { done = 1; break; }
  }
  struct gbv_stats s;
  uint8_t *b = (uint8_t *)&s;
  for (size_t i = 0; i < sizeof s; i++) b[i] = core->busRead8(core, GBV_STATS_ADDR + (uint32_t)i);
  if (sound_log) fclose(sound_log);
  if (frame_log) fclose(frame_log);
  if (sub_log) fclose(sub_log);
  printf("{\"model\":\"%s\",\"done\":%d,\"emu_frames\":%u,\"fifo_starved\":%u,\"fifo_starved_playing\":%u,\"shots\":%u,\"events_fired\":%u,",
         MODEL_NAME, done, frame, fifo_starved, fifo_starved_playing, shots_taken, evi);
  printf("\"sd_reads\":%u,\"max_lba\":%u,\"stop_calls\":%u,\"stopped_frames\":%u,", sd_reads, max_lba, stop_calls, stopped_frames);
#define U(f) printf("\"" #f "\":%u,", (unsigned)s.f)
#define I(f) printf("\"" #f "\":%d,", (int)s.f)
  U(magic); U(state); U(error); U(cart); U(screen); U(sel); U(top); U(count); U(locked); U(lock_screen); U(presents); U(pal_frees); U(pal_used); U(saves_ok); U(saves_failed);
  U(list_scans); U(iwov); U(song_frames); U(song_errors); U(song_mp3_mode); U(underruns); U(audio_played); U(guard);
  U(tod_ms); U(clock_sets); U(ring_kind); U(ring_vbl); U(alarms_fired); U(snoozes); U(stops); U(missed);
  U(ring_default); U(ring_loops); U(imports_ok); U(imports_failed); U(copy_bytes); U(stopwatch_ms); U(countdown_ms);
  U(alarm_count); U(main_view); U(input_gap_max); U(song_cycles); U(song_cycles_max); U(snd_kind); U(snd_errors); U(countdown_ends); U(clock_follows); U(night); U(vblanks); U(rtc_state); U(rtc_reads); U(rtc_writes); U(file_index); U(bookmark_frame);
  { const uint8_t *tb = rtc_written;                /* the last date/time the app wrote to the clock */
    printf("\"rtc_bytes\":\"%02x %02x %02x %02x %02x %02x %02x\",", tb[0], tb[1], tb[2], tb[3], tb[4], tb[5], tb[6]); }
  printf("\"seek\":[");
  unsigned ns = s.seeks < 16 ? s.seeks : 16;
  for (unsigned i = 0; i < ns; i++) {
    struct gbv_seek_log *l = &s.seek[(s.seeks - ns + i) % 16];
    printf("%s{\"from\":%u,\"target\":%u,\"key\":%u,\"key_audio\":%u,\"resume_frame\":%d,\"resume_abs\":%u,\"resume_av\":%d,\"vbl\":%u}",
           i ? "," : "", l->from_frame, l->target_frame, l->key_frame, l->key_audio, (int)l->resume_frame, l->resume_abs,
           (int)l->resume_av, l->vbl);
  }
  printf("],\"events\":[%s],\"file\":\"%.63s\",\"text\":\"", log, s.file);
  for (uint32_t a = GBV_STATS_TEXT; a < GBV_STATS_ADDR + 0x1000; a++) {
    uint8_t c = core->busRead8(core, a);
    if (!c) break;
    if (c == '\n') printf("\\n");
    else if (c == '"' || c == '\\') printf("\\%c", c);
    else if (c >= 32 && c < 127) putchar(c);
  }
  printf("\",\"sub_text\":\"");
  for (uint32_t a = GBV_STATS_SUB; a < GBV_STATS_TEXT; a++) {
    uint8_t c = core->busRead8(core, a);
    if (!c) break;
    if (c == '\n') printf("\\n");
    else if (c == '"' || c == '\\') printf("\\%c", c);
    else if (c >= 32) putchar(c);
  }
  printf("\"}\n");
  if (getenv("OAM_DUMP")) {                       /* the sprites that are on (debugging) */
    FILE *of = fopen(getenv("OAM_DUMP"), "w");
    for (unsigned i = 0; i < 128; i++) {
      uint16_t a0 = core->busRead16(core, 0x07000000u + i * 8), a1 = core->busRead16(core, 0x07000000u + i * 8 + 2),
               a2 = core->busRead16(core, 0x07000000u + i * 8 + 4);
      if ((a0 & 0x0300) != 0x0200) fprintf(of, "%u %04x %04x %04x\n", i, a0, a1, a2);
    }
    fclose(of);
    if (getenv("VRAM_DUMP")) {
      FILE *vf = fopen(getenv("VRAM_DUMP"), "wb");
      for (uint32_t a = 0x06000000u; a < 0x06018000u; a += 2) { uint16_t v = core->busRead16(core, a); fwrite(&v, 2, 1, vf); }
      fclose(vf);
    }
  }
  if (prof) {
    FILE *pf = fopen(prof, "w");
    for (unsigned b = 0; b < 0x8801; b++)
      if (prof_hist[b]) fprintf(pf, "%08x %llu\n", b < 0x800 ? 0x03000000u + (b << 4) : b < 0x4800 ? 0x08000000u + ((b - 0x800) << 4) : b < 0x8800 ? 0x02000000u + ((b - 0x4800) << 4) : 0, (unsigned long long)prof_hist[b]);
    fclose(pf);
  }
  core->deinit(core);
  if (image_file) fclose(image_file);
  return done ? 0 : 1;
}
