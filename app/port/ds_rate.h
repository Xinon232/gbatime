/* halimj, 2026. GPL-3.0-or-later.
 * DS: a song's 16-bit sound at the rate the sound hardware mixes: 32.7 kHz on
 * the DS, 47.6 kHz on the DSi (in DSi mode). The channels themselves only
 * repeat or skip samples, which is heard as a metallic edge; this is the
 * converter's 16-tap filter (resample_tables.h) with an exact clock:
 * everything is counted in 33.5 MHz bus cycles, so the sound never drifts
 * against the timer that brings it, however long it plays. */
#pragma once
#include <stdint.h>
#include <string.h>
#include "resample_tables.h"
struct DsRate {
 unsigned t16;      /* bus cycles per 16 samples of the song */
 unsigned mix;      /* bus cycles per sample of the mixer: 1024 or 704 */
 unsigned pos;      /* the next output: 1/t16 samples after hist[8] */
 unsigned recip;    /* 2^32 / t16: pos to the filter's phase */
 const int16_t (*tab)[RS_TAPS];
 int16_t l[RS_TAPS+16],r[RS_TAPS+16];
};
/* div64: the timer counts 64 cycles a tick (songs below 8.2 kHz). */
static void ds_rate_begin(struct DsRate *s,unsigned rate,int dsi){
 memset(s,0,sizeof *s);
 s->mix=dsi?704u:1024u;
 s->t16=!dsi&&rate==32768?16384u:(33513982u*16u+rate/2)/rate;   /* 32768 Hz on the DS: sample for sample */
 if(s->t16>65535u)s->t16=(s->t16+32u)&~63u;
 s->recip=0xffffffffu/s->t16;
 s->tab=dsi||rate<34000?RS_UP:rate<46000?RS_44100:RS_48000;
}
/* An exact clock instead: t16 bus cycles per 16 samples (below 65536). */
static inline void ds_rate_clock(struct DsRate *s,unsigned t16){s->t16=t16;s->recip=0xffffffffu/t16;}
static inline int ds_rate_clip(int v){v=(v+8192)>>14;return v>32767?32767:v<-32768?-32768:v;}
/* 16 samples of the song (ring positions at .., ring of mask + 1) to
 * outl / outr from w on (rings of omask + 1); returns the new w. */
static unsigned ds_rate_put(struct DsRate *s,const int16_t *l,const int16_t *r,unsigned at,unsigned mask,
                            int16_t *outl,int16_t *outr,unsigned w,unsigned omask){
 if(s->t16==16u*s->mix){
  for(unsigned i=0;i<16;i++){unsigned p=(at+i)&mask;outl[w]=l[p];outr[w]=r[p];w=(w+1)&omask;}
  return w;
 }
 memmove(s->l,s->l+16,RS_TAPS*2);memmove(s->r,s->r+16,RS_TAPS*2);
 for(unsigned i=0;i<16;i++){unsigned p=(at+i)&mask;s->l[RS_TAPS+i]=l[p];s->r[RS_TAPS+i]=r[p];}
 unsigned pos=s->pos,step=16u*s->mix,t=s->t16,i=0;
 for(;;){
  while(pos>=t){pos-=t;i++;}
  if(i>=16)break;
  const int16_t *h=s->tab[(unsigned)(((uint64_t)pos*s->recip)>>24)&(RS_PHASES-1)],*a=s->l+i+1,*b=s->r+i+1;
  int x=0,y=0;
  for(unsigned k=0;k<RS_TAPS;k+=4){
   x+=h[k]*a[k]+h[k+1]*a[k+1]+h[k+2]*a[k+2]+h[k+3]*a[k+3];
   y+=h[k]*b[k]+h[k+1]*b[k+1]+h[k+2]*b[k+2]+h[k+3]*b[k+3];
  }
  outl[w]=(int16_t)ds_rate_clip(x);outr[w]=(int16_t)ds_rate_clip(y);w=(w+1)&omask;
  pos+=step;
 }
 s->pos=pos+(i-16)*t;
 return w;
}
