/* halimj, 2026. GPL-3.0-or-later.
 * gbatime: the layout of gbavideo's statistics block (the copied sound,
 * list and input code writes its fields), with gbatime's fields at the end.
 * The player's state and counters at a fixed EWRAM address, for the
 * emulator tests (tests/emu/runner.c reads them; tests/test_player.py checks
 * them). The app works the same without anyone reading them. Times are
 * VBlanks or CPU cycles (16.78 MHz); sound positions are samples from the
 * start of the file ("abs"). */
#ifndef GBV_STATS_H
#define GBV_STATS_H
#include <stdint.h>

#define GBV_STATS_ADDR 0x0203F000u
#define GBV_STATS_MAGIC 0x31544247u   /* "GBT1" */
#define GBV_STATS_TEXT (GBV_STATS_ADDR + 0xC00u)   /* last message on screen, NUL terminated */
#define GBV_STATS_SUB (GBV_STATS_ADDR + 0x900u)    /* the subtitle text on screen (lines separated by '\n') */

enum { ST_BOOT, ST_PICKER, ST_PLAYING, ST_PAUSED, ST_SEEKING, ST_ENDED, ST_ERROR, ST_FILE_ERROR, ST_MENU, ST_SPEEDTEST_DONE };
/* gbatime's screens (stats->screen) */
enum { SCR_NONE, SCR_LIST, SCR_PROMPT, SCR_MENU, SCR_ANGLE, SCR_SEEK, SCR_SETTINGS, SCR_CHOICE, SCR_ABOUT,
       SCR_PLAYBACK, SCR_MESSAGE, SCR_SLEEP, SCR_SUBS, SCR_IMPORT, SCR_DEFAULTS,
       SCR_CLOCK = 20, SCR_STOPWATCH, SCR_COUNTDOWN, SCR_SETTIME, SCR_LOCK, SCR_RING, SCR_ALARM, SCR_SOUND, SCR_COPY, SCR_MISSED, SCR_SECRET, SCR_SETDATE, SCR_SET_GENERAL, SCR_SET_ALARMS, SCR_SET_DISPLAY };

struct gbv_seek_log {          /* one seek */
  uint32_t from_frame;         /* picture on screen when the key was pressed */
  uint32_t target_frame;       /* from_frame +- the seek step */
  uint32_t key_frame;          /* keyframe it landed on */
  uint32_t key_audio;          /* sound position of that keyframe (index) */
  uint32_t resume_frame;       /* first picture shown when playback went on */
  uint32_t resume_abs;         /* sound position that started with it */
  int32_t resume_av;           /* sound read position - resume_abs when it started */
  uint32_t vbl;                /* VBlank of the seek */
};

struct gbv_stats {
  uint32_t magic, state, error, cart;                                /* 0 */
  uint32_t frame_mode, boost, files, file_index;                     /* 16 */
  uint32_t frames_total, shown_frame, frames_decoded, frames_skipped;   /* 32 */
  uint32_t frames_late, frames_dropped, max_late_vbl, catchups;      /* 48 */
  uint32_t underruns, underrun_samples, irq_count, audio_played;     /* 64 */
  uint32_t bytes_read, read_calls, stall_reads, audio_first_reads;   /* 80 */
  uint32_t seeks, pauses, boost_changes, boost_rewinds;              /* 96 */
  int32_t av_offset, av_max, av_min;                                 /* 112: sound read position - shown frame's sound, at each on-time picture */
  uint32_t shown_abs;                                                /* 124 */
  uint32_t vblanks, height, fps_num, fps_den;                        /* 128 */
  uint32_t audio_format, audio_rate, iwram_used, ewram_used;         /* 144 */
  uint32_t file_size_lo, file_size_hi, key_offset_lo, key_offset_hi; /* 160 */
  uint32_t ring_min, audio_min, overlay, linkmap;                    /* 176 */
  uint32_t decode_max, read_max, vbl_now, audio_dropped;             /* 192 */
  uint32_t boost_vbl, boost_abs, played_frames, ended_vbl;           /* 208 */
  uint32_t shown_vbl, start_vbl, gain, boost_from;                   /* 224: boost_from: sound read position at the key, boost_abs: where the new gain starts */
  uint32_t restarts;                                                 /* 240: sound starts (start, after seeks and pauses) */
  int32_t restart_av_max;                                            /* largest |sound read position - picture's sound position| at those starts */
  uint32_t widescreen, pal_used;
  struct gbv_seek_log seek[16];                                      /* 256 */
  char file[64];                                                     /* 768 */
  /* Phase 2: the app */
  uint32_t screen, sel, top, count;                                  /* 832: UI screen (SCR_*), selected row, first row shown, rows */
  uint32_t locked, lock_screen, presents, pal_frees;                 /* 848: locked; the lock screen design; pictures shown (Mode 4 page switches); palette clean-ups */
  uint32_t angle, bookmark_saves, bookmark_frame, start_frame;       /* 864: angle; bookmarks saved; frame of the last one; keyframe playback started at */
  uint32_t saves_ok, saves_failed, seek_step, guard;                 /* 880: save file writes; seek step (s); keys guarded after a wake */
  uint32_t frames_passed_off, resync_frame, menu_opens, list_scans;  /* 896: pictures not decoded while the screen was off; first picture after it */
  uint32_t boost_on, unlocks, lock_vbl, unlock_vbl;                  /* 912 */
  uint32_t busy_presses, save_vbl_max, settings_saves, screen_off;   /* 928: (tests) presses after a busy stretch; longest save (VBlanks); settings saves; screen off (lock) */
  /* Phase 3: subtitles */
  uint32_t sub_status, sub_on, sub_imported, sub_cues;               /* 944: SUBS_*; on; imported link; cues indexed */
  uint32_t sub_found, sub_enc, sub_builds, sub_build_cycles;         /* 960: timing lines found; encoding (SRT_*); index builds; cycles of the last */
  uint32_t sub_reads, sub_shown, sub_sprites, sub_tiles;             /* 976: .srt reads (callbacks); sprites shown; their count; tiles */
  uint32_t sub_changes, sub_late, sub_late_max, sub_cue;             /* 992: text changes; changes > 3 cs (two refreshes) after their time; most late (cs); first cue shown (0xFFFF none) */
  uint32_t sub_count, sub_lines, sub_size_used, sub_shrunk;          /* 1008: cues shown; lines; size drawn; cues drawn smaller */
  uint32_t sub_cut, sub_inplace, sub_work_max, sub_t;                /* 1024: cues with lines left out; drawn in place; longest piece of work (cycles); subtitle time (cs) */
  uint32_t resyncs, links_saved, sub_timing, refills_lost;          /* 1040: stream started again after the menu used the ring; links saved; timing (cs); sound refills lost (interrupts off too long: samples skipped to stay in step) */
  uint32_t snd_packets, snd_cycles, snd_max, input_gap_max;         /* 1056: packets' sound decoded; their cycles; the most for one; most refreshes between two key reads */
  uint32_t flips, flip_line_max, pal_loads, pal_spills;              /* 1072: buffer swaps; latest scanline at a swap; palette loads; ones that ended outside the VBlank (a visible line drawn with part of the old palette) */
  uint32_t speed16, speed4, speed64, speed1, speedj, rtc_state, rtc_reads, rtc_writes;  /* 1088: speed test ROM (KiB/s): 16 / 4 / 64 / 1 sectors at a time, 16 at random places; gbatime 5.1: the last real-time clock read (0 none yet, 1 OK, 2 no clock, 3 not set), reads, writes */
  uint32_t menu_key_vbl, menu_drawn_vbl, resync_vbls, resync_pics;   /* 1120: SELECT taken; the menu drawn; the last restart after the menu (refreshes); pictures it decoded */
  uint32_t resync_bytes, resync_max_vbls, menu_pad[2];               /* 1136: bytes it read; the longest restart; [0]: menu closed -> next picture shown (refreshes); [1]: menus left with the kept picture (4.0) */
  /* 5.0: songs (song.c) */
  uint32_t iwov, song_kind, song_rate, song_ms;                       /* 1152: IWRAM overlay loaded (iwov.h); 1 MP3 / 2 GB3; output rate; time on the clock (ms) */
  uint32_t song_total_ms, song_frames, song_cycles, song_cycles_max;  /* 1168: length (ms, 0: unknown yet); frames / blocks decoded; decoding cycles (sum; one frame's most) */
  uint32_t song_errors, song_arena, song_seek_ms, song_mp3_mode;      /* 1184: decoder errors (frames skipped); MP3 decoder memory used; the last seek's target; MP3 decoder mode */
  /* gbatime */
  uint32_t tod_ms, clock_sets, ring_kind, ring_vbl;                   /* 1200: time of day shown (ms); times set; ringing (0 no, 1 alarm, 2 countdown); refresh it began */
  uint32_t alarms_fired, snoozes, stops, missed;                      /* 1216: rings started; snoozes; stopped by A; ended unanswered (5 min) */
  uint32_t ring_default, ring_loops, imports_ok, imports_failed;      /* 1232: rings with the built-in sound; times the sound started again; imports */
  uint32_t copy_bytes, stopwatch_ms, countdown_ms, alarm_count;       /* 1248: bytes of the last import; stopwatch shown; countdown left; alarms */
  uint32_t main_view, snd_kind, snd_errors, countdown_ends;           /* 1264: 0 clock / 1 stopwatch / 2 countdown; sound playing (0 none, 1 built-in, 2 MP3, 3 GB3: sound.h); sound files that failed; countdowns ended */
  uint32_t clock_follows, night, clock_pad[2];                        /* 1280: 6.5: the cart clock read again while running; 6.8: night mode */
};
_Static_assert(__builtin_offsetof(struct gbv_stats, seek) == 256, "stats layout");
_Static_assert(sizeof(struct gbv_stats) == 1296, "stats layout");

#ifdef GBT_PORT
extern struct gbv_stats port_stats;   /* (the DS and 3DS: plain RAM) */
extern char port_stats_text[256];
#undef GBV_STATS_TEXT
#define GBV_STATS_TEXT ((uintptr_t)port_stats_text)
#define STATS ((volatile struct gbv_stats *)&port_stats)
#else
#define STATS ((volatile struct gbv_stats *)GBV_STATS_ADDR)
#endif
#endif
