/* Halim Jarrar, 2026. GPL-3.0-or-later.
 * A folder listing for gbatime: its sub-folders (BROWSE_SOUNDS: the import
 * browser) and .mp3 / .gac files, folders first, each part sorted by name
 * (case and accents folded, as gbamp3). Hidden entries, names starting with
 * '.' and the save folder GBATIME.SYS are left out. BROWSE_FILES: only the
 * files (the sounds in /gbatime). */
#ifndef GBV_BROWSE_H
#define GBV_BROWSE_H
#include <stdint.h>
#define BROWSE_MAX 1024u
enum { BROWSE_SOUNDS, BROWSE_FILES };
unsigned browse_scan(const char *dir, unsigned kind);
const char *browse_name(unsigned i);
int browse_is_dir(unsigned i);
uint64_t browse_size(unsigned i);
/* The entry with this name, or -1. */
int browse_find(const char *name);
#endif
