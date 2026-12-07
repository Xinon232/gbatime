/* Halim Jarrar, 2026. GPL-3.0-or-later with the additional permission described in NOTICES.md (linking with the Helix MP3 decoder).
 * gbavideo 5.0: the GAC v4 file parser of gbamp3 17.0 (player/src/gac4.c:
 * header, metadata, seek table, block frame count); the block decoder is
 * gbv_gac.c's (gbv_gac_block). GAC_FORMAT.md in gbamp3 has the format. */
#include "gac4.h"
static unsigned le32(const unsigned char*p){return (unsigned)p[0]|((unsigned)p[1]<<8)|((unsigned)p[2]<<16)|((unsigned)p[3]<<24);}
static unsigned fnv(unsigned hash,const unsigned char*p,unsigned n){for(unsigned j=0;j<n;j++)hash=(hash^p[j])*16777619u;return hash;}
unsigned gac_fnv(unsigned hash,const unsigned char*p,unsigned n){return fnv(hash,p,n);}
int gac_header(const unsigned char*p,unsigned bytes,unsigned file_size,struct GacInfo*out){
 static const unsigned char magic[8]={'G','B','C','A','C','H','E',0};
 if(bytes<16)return 0;
 for(unsigned j=0;j<8;j++)if(p[j]!=magic[j])return 0;
 if(!p[9]&&p[8]>=1&&p[8]<=3)return -1;                /* GAC v1..v3: reconvert */
 if(bytes!=GAC_HEADER||p[8]!=4||p[9]||p[10]!=64||p[11]||le32(p+12)!=3||le32(p+24)!=GAC_BLOCK||le32(p+44)!=512)return 0;
 unsigned rate=le32(p+16),channels=le32(p+20),blocks=le32(p+28),total=le32(p+32),seek=le32(p+36),audio=le32(p+40),art=le32(p+48);
 if(rate!=32768&&rate!=44151)return 0;
 if(channels!=1&&channels!=2)return 0;
 if(art==0){if(seek!=576||le32(p+56))return 0;}else if((art!=2048&&art!=8192)||seek!=576+art)return 0;   /* v1.8: 64x64 covers too */
 if(!total||total>0x7fffffffu||!blocks||blocks>total||blocks>(0x7fffffffu-seek)/GAC_BLOCK/2)return 0;
 if((total-1)/blocks>=GAC_MAX_FRAMES)return 0;       /* cannot hold the frames */
 if(audio!=((seek+4*blocks+511)&~511u)||file_size!=audio+blocks*GAC_BLOCK)return 0;
 out->rate=rate;out->total=total;out->blocks=blocks;out->channels=channels;out->seek=seek;out->audio=audio;out->meta=64;out->art=art?576:0;out->art_bytes=art;
 return 1;
}
/* One NUL-terminated field: valid UTF-8 without controls, zero after the NUL. */
static int utf8_field(const unsigned char*p,unsigned n){
 unsigned j=0;
 while(j<n&&p[j]){
  unsigned a=p[j],k=a<0x80?0:a>=0xc2&&a<=0xdf?1:a>=0xe0&&a<=0xef?2:a>=0xf0&&a<=0xf4?3:4;
  if(k==4||(a<0x20)||a==0x7f||j+k>=n)return 0;
  unsigned c=a&(k?(0x3fu>>k):0x7fu);
  for(unsigned i=1;i<=k;i++){unsigned b=p[j+i];if(b<0x80||b>0xbf)return 0;c=c<<6|(b&63);}
  if((k==2&&c<0x800)||(k==3&&(c<0x10000||c>0x10ffff))||(c>=0xd800&&c<=0xdfff)||(c>=0x80&&c<0xa0))return 0;
  j+=k+1;
 }
 if(j>=n)return 0;
 for(;j<n;j++)if(p[j])return 0;
 return 1;
}
int gac_metadata_valid(const unsigned char*h,const unsigned char*p){
 static const unsigned char magic[8]={'G','A','C','M','E','T','A','3'};
 if(h[8]!=4||fnv(2166136261u,p,512)!=le32(h+52))return 0;
 for(unsigned j=0;j<8;j++)if(p[j]!=magic[j])return 0;
 /* GACMETA3: u16 track, track total, disc, disc total; UTF-8 title 128,
  * artist 96, album 96, album artist 96, genre 64; bytes 496..511 zero. */
 static const unsigned short at[5]={16,144,240,336,432},len[5]={128,96,96,96,64};
 for(unsigned f=0;f<5;f++)if(!utf8_field(p+at[f],len[f]))return 0;
 for(unsigned j=496;j<512;j++)if(p[j])return 0;
 return 1;
}
int gac_cover_valid(const unsigned char*h,const unsigned char*p){
 unsigned n=le32(h+48);return h[8]==4&&(n==2048||n==8192)&&fnv(2166136261u,p,n)==le32(h+56);
}
int gac_seek_check(struct GacSeekCheck*c,const unsigned char*e,unsigned n,const struct GacInfo*info){
 if(!c->count&&!c->hash){c->hash=2166136261u;c->prev=0;}
 for(unsigned j=0;j<n;j++){
  unsigned v=le32(e+4*j);
  if(c->count==0?v!=0:(v<=c->prev||v-c->prev>GAC_MAX_FRAMES))return 0;
  if(v>=info->total||c->count>=info->blocks)return 0;
  c->prev=v;c->count++;
 }
 c->hash=fnv(c->hash,e,4*n);
 return 1;
}
int gac_seek_done(const struct GacSeekCheck*c,const unsigned char*h,const struct GacInfo*info){
 return c->count==info->blocks&&info->total-c->prev<=GAC_MAX_FRAMES&&c->hash==le32(h+60);
}
unsigned gac_block_frames(const unsigned char*b){
 unsigned n=(unsigned)b[0]|((unsigned)b[1]<<8);
 return n<1?1:n>GAC_MAX_FRAMES?GAC_MAX_FRAMES:n;
}
