#pragma once
/* halimj, 2026. GPL-3.0-or-later. */
struct MP3Header {unsigned bytes,rate,channels,samples,bitrate;};
int mp3_header(const unsigned char *p,struct MP3Header *h);
