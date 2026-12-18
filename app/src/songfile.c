/* halimj, 2026. GPL-3.0-or-later with the additional permission described in NOTICES.md (linking with the Helix MP3 decoder).
 * Reading a song file (songfile.h), after gbamp3 17.0's storage.c. */
#include <string.h>
#include "songfile.h"
#include "ff.h"

static FIL file;
static unsigned opened, kind, error;
static uint8_t *buffer;                 /* SF_BUFFER bytes: [pos, valid) unread, 8 zero bytes behind */
static unsigned base, pos, valid, end;  /* file offset of buffer[0]; the audio's end */
static struct GacInfo gac;
static unsigned gac_block, gac_frame;
static struct MP3Header first;
static unsigned audio_start, have_first, xing_bytes;
static uint8_t toc[100], have_toc;

static unsigned ends_ci(const char *s, const char *e) {
  unsigned n = strlen(s), m = strlen(e);
  if (n < m) return 0;
  for (unsigned i = 0; i < m; i++) {
    char a = s[n - m + i];
    if (a >= 'A' && a <= 'Z') a += 32;
    if (a != e[i]) return 0;
  }
  return 1;
}

#ifdef GBT_FORMATS
#include "ext_audio.h"
unsigned sf_kind_of(const char *name) {
  return ends_ci(name, ".mp3") ? SONG_MP3 : ends_ci(name, ".gac") ? SONG_GAC : ext_kind(name) ? SONG_EXT : SONG_NONE;
}
#else
unsigned sf_kind_of(const char *name) { return ends_ci(name, ".mp3") ? SONG_MP3 : ends_ci(name, ".gac") ? SONG_GAC : SONG_NONE; }
#endif
unsigned sf_kind(void) { return kind; }
const struct GacInfo *sf_gac(void) { return &gac; }
const struct MP3Header *sf_mp3_first(void) { return have_first ? &first : 0; }

/* (gbamp3 storage.c refill) at least `needed` bytes from pos on: 1, 0 at the end, < 0 an error */
static int refill(unsigned needed) {
  if (error) return -(int)error;
  if (valid - pos >= needed) return 1;
  unsigned left = valid - pos;
  memmove(buffer, buffer + pos, left);
  base += pos;
  pos = 0;
  valid = left;
  unsigned n = SF_BUFFER - 8 - left;
  if (n > end - base - left) n = end - base - left;
  if (n) {
    UINT got = 0;
    FRESULT r = f_read(&file, buffer + left, n, &got);
    if (r != FR_OK || got != n) { error = 1; return -1; }
    valid += got;
  }
  memset(buffer + valid, 0, 8);
  return valid >= needed ? 1 : 0;
}

static int at(unsigned offset) {
  if (!opened || offset > end) return -3;
  if (f_lseek(&file, offset) != FR_OK || f_tell(&file) != offset) { error = 1; return -1; }
  base = offset;
  pos = valid = 0;
  return 0;
}

void *sf_spare_fil(void) { sf_close(); return &file; }

void sf_close(void) {
  if (opened) f_close(&file);
  opened = 0;
}

static unsigned le32(const uint8_t *p) { return (unsigned)p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24; }
static unsigned be32(const uint8_t *p) { return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]; }

/* The Xing / Info header in the first frame: its byte count and table of contents. */
static void read_xing(const uint8_t *f, unsigned bytes) {
  unsigned v1 = (f[1] >> 3 & 3) == 3, mono = (f[3] >> 6) == 3;
  unsigned o = 4 + (v1 ? (mono ? 17 : 32) : (mono ? 9 : 17));
  if (o + 8 > bytes || (memcmp(f + o, "Xing", 4) && memcmp(f + o, "Info", 4))) return;
  unsigned flags = be32(f + o + 4), p = o + 8;
  if (flags & 1) p += 4;                                      /* frames */
  if (flags & 2) { if (p + 4 <= bytes) xing_bytes = be32(f + p); p += 4; }
  if ((flags & 4) && p + 100 <= bytes) { memcpy(toc, f + p, 100); have_toc = 1; }
}

int sf_open(const char *path, unsigned k, uint8_t *buf) {
  sf_close();
  buffer = buf;
  error = 0;
  kind = k;
  have_first = have_toc = 0;
  xing_bytes = 0;
  if (f_open(&file, path, FA_READ) != FR_OK) return -1;
  opened = 1;
  end = (unsigned)(f_size(&file) > 0x7fffffffu ? 0x7fffffffu : f_size(&file));
  base = pos = valid = 0;
  if (end < 4) return -3;
  if (kind == SONG_GAC) {
    int r = refill(64);
    if (r < 0) return r;
    int h = r ? gac_header(buffer, 64, end, &gac) : 0;
    if (h < 0) return -4;
    if (h != 1) return -3;
    if (refill(576) != 1 || !gac_metadata_valid(buffer, buffer + 64)) return -3;
    static uint8_t head[64];
    memcpy(head, buffer, 64);
    /* the whole seek table, checked once (gbamp3) */
    struct GacSeekCheck c = {0, 0, 0};
    for (unsigned j = 0; j < gac.blocks;) {
      unsigned n = gac.blocks - j;
      if (n > 1024) n = 1024;
      if (at(gac.seek + 4 * j) || (r = refill(4 * n)) < 0) return -1;
      if (!r || !gac_seek_check(&c, buffer + pos, n, &gac)) return -3;
      j += n;
    }
    if (!gac_seek_done(&c, head, &gac)) return -3;
    gac_block = gac_frame = 0;
    return at(gac.audio);
  }
  int r = refill(10);
  if (r < 0) return r;
  if (valid >= 10 && !memcmp(buffer, "ID3", 3)) {
    if (buffer[3] < 2 || buffer[3] > 4 || buffer[4] == 255 || ((buffer[6] | buffer[7] | buffer[8] | buffer[9]) & 128)) return -3;
    unsigned skip = 10 + ((unsigned)buffer[6] << 21) + ((unsigned)buffer[7] << 14) + ((unsigned)buffer[8] << 7) + buffer[9];
    if (buffer[3] == 4 && (buffer[5] & 16)) skip += 10;
    if (skip > end - 4) return -3;
    if (at(skip)) return -1;
  }
  /* the end of the audio: before an ID3v1 tag */
  if (end >= 128 + 4) {
    uint8_t t[3];
    UINT got = 0;
    unsigned b = base;
    if (f_lseek(&file, end - 128) == FR_OK && f_read(&file, t, 3, &got) == FR_OK && got == 3 && !memcmp(t, "TAG", 3)) end -= 128;
    if (at(b)) return -1;
  }
  audio_start = base;
  uint8_t *f;
  unsigned n;
  r = sf_mp3_next(&f, &n);
  if (r != 1) return r < 0 ? r : -3;
  read_xing(f, n);
  audio_start = base + pos - n;
  return at(audio_start);
}

/* A frame header at buffer[p] whose next frame starts with a header too (or the audio ends there). */
static int frame_at(unsigned p, struct MP3Header *h) {
  if (!mp3_header(buffer + p, h)) return 0;
  if (have_first && (h->rate != first.rate || h->channels != first.channels)) return 0;
  return 1;
}

int sf_mp3_next(uint8_t **data, unsigned *bytes) {
  if (error) return -1;
  if (!opened) return -3;
  struct MP3Header h;
  for (unsigned scanned = 0;; scanned++) {
    int r = refill(4);
    if (r < 0) return r;
    if (!r) return 0;
    unsigned remain = end - base - pos;
    if (remain >= 32 && refill(32) > 0 && !memcmp(buffer + pos, "APETAGEX", 8)) return 0;   /* (an APE tag at the end) */
    if (frame_at(pos, &h)) {
      r = refill(h.bytes + 4);
      if (r < 0) return r;
      /* the next frame's header must follow (resynchronising after junk), unless the audio ends */
      struct MP3Header h2;
      if (r > 0 && !frame_at(pos + h.bytes, &h2) && h.bytes + 4 <= end - base - pos && scanned < 65536 && have_first) {
        pos++;
        continue;
      }
      if (h.bytes > end - base - pos) return 0;   /* (a cut last frame) */
      if (!have_first) { first = h; have_first = 1; }
      *data = buffer + pos;
      *bytes = h.bytes;
      pos += h.bytes;
      return 1;
    }
    if (scanned >= 65536) return -3;               /* 64 KiB without a frame */
    pos++;
  }
}

int32_t sf_mp3_seek(uint32_t ms, uint32_t length_ms) {
  if (!opened || !have_first) return -3;
  unsigned bytes = end - audio_start;
  uint64_t off;
  if (length_ms && ms >= length_ms) ms = length_ms ? length_ms - 1 : 0;
  if (have_toc && length_ms) {
    /* Xing: the byte position (of 256) at each percent of the time */
    uint32_t pct = (uint32_t)((uint64_t)ms * 100u * 256u / length_ms);   /* percent, Q8 */
    unsigned i = pct >> 8, fr = pct & 255;
    unsigned a = toc[i < 100 ? i : 99], b = i < 99 ? toc[i + 1] : 256;
    unsigned total = xing_bytes && xing_bytes <= bytes ? xing_bytes : bytes;
    off = ((uint64_t)a * 256 + (uint64_t)(b - a) * fr) * total / 65536u;
  } else if (length_ms) {
    off = (uint64_t)ms * bytes / length_ms;
  } else {
    off = (uint64_t)ms * (first.bitrate / 8u) / 1000u;
  }
  if (off >= bytes) off = bytes ? bytes - 1 : 0;
  if (at(audio_start + (unsigned)off)) return -1;
  /* the next frame (sf_mp3_next finds the sync: two headers in a row) */
  uint8_t *f;
  unsigned n;
  int r = sf_mp3_next(&f, &n);
  if (r < 0) return r;
  if (r == 0) return (int32_t)ms;
  pos -= n;                                         /* (read again by the player) */
  return (int32_t)ms;
}

int sf_gac_next(uint8_t **block, unsigned *frames) {
  if (error) return -1;
  if (!opened || kind != SONG_GAC) return -3;
  if (gac_block == gac.blocks || gac_frame >= gac.total) return 0;
  int r = refill(GAC_BLOCK);
  if (r < 0) return r;
  if (!r) return -3;
  unsigned n = gac_block_frames(buffer + pos), left = gac.total - gac_frame;
  *frames = n < left ? n : left;
  gac_frame += *frames;
  *block = buffer + pos;
  pos += GAC_BLOCK;
  gac_block++;
  return 1;
}

static int seek_entry(unsigned b, unsigned *v) {
  uint8_t e[4];
  UINT got = 0;
  if (f_lseek(&file, gac.seek + 4 * b) != FR_OK || f_read(&file, e, 4, &got) != FR_OK || got != 4) { error = 1; return -1; }
  *v = le32(e);
  return 0;
}

int sf_gac_seek(uint32_t target, uint32_t *first_frame) {
  if (!opened || kind != SONG_GAC) return -3;
  if (target >= gac.total) target = gac.total - 1;
  /* the last block starting at or before the target (gbamp3) */
  unsigned lo = 0, hi = gac.blocks - 1, f0 = 0;
  while (lo < hi) {
    unsigned mid = lo + (hi - lo + 1) / 2, v;
    if (seek_entry(mid, &v)) return -1;
    if (v <= target) lo = mid;
    else hi = mid - 1;
  }
  if (lo && seek_entry(lo, &f0)) return -1;
  gac_block = lo;
  gac_frame = f0;
  *first_frame = f0;
  return at(gac.audio + lo * GAC_BLOCK);
}
