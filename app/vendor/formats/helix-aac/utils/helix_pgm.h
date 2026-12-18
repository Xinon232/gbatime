/* gbamp3 (3DS): tables in ordinary memory (arduino-libhelix's PROGMEM access). */
#pragma once
#define PROGMEM
#define pgm_read_byte(p) (*(const unsigned char *)(p))
#define pgm_read_word(p) (*(const unsigned short *)(p))
