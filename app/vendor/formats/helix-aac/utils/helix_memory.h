/* gbamp3 (3DS): the AAC decoder's buffers from the heap (macros: the MP3
 * decoder's helix_malloc, an arena in main.c, is a different function). */
#pragma once
#include <stdlib.h>
#define helix_malloc(n) malloc(n)
#define helix_free(p) free(p)
