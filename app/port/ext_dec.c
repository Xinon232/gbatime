/* halimj, 2026. GPL-3.0-or-later.
 * gbamp3 on the 3DS: decoding FLAC, WAV, OGG Vorbis, Opus and AAC (.m4a /
 * .mp4 audio, .aac ADTS) to 16-bit stereo at the song's own rate (halved
 * above 48 kHz, quartered above 96 kHz: the DSP's range). One song at a
 * time; the files are read with stdio ("sdmc:/"). M4A: a small MP4 reader
 * (moov, the first sound track, its sample tables) feeds the AAC decoder
 * (FAAD2) raw frames. */
#include "ext_audio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dr_flac.h"
#include "dr_wav.h"
#include "opusfile.h"
#include "neaacdec.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

static unsigned kind_now,src_rate,down,out_rate;
static drflac *fl;
static drwav wv;
static unsigned wv_on;
static stb_vorbis *vb;
static OggOpusFile *op;
static int16_t mix[4096*8];   /* multichannel frames before the downmix */

/* ---- AAC ---- */
static NeAACDecHandle aac;
static FILE *af;
static unsigned char abuf[16384];
static unsigned char *aptr;
static int alen,aeof;
static const int16_t *apcm;   /* the decoder's own buffer */
static unsigned a_begun;
static unsigned apcm_n,apcm_at,a_chans;
/* M4A: the sound track's samples (AAC frames) */
static unsigned m4a,ns,cur;
static uint32_t *soff,*ssz;
static uint32_t timescale,delta1;
static uint32_t *stts_n,*stts_d;static unsigned nstts;
/* ADTS: the file's audio start and size, its length (counted at the first
 * seek), the samples per frame (HE-AAC: 2048) */
static uint32_t a_start,a_size,a_ms,a_spf;

static void path_sd(const char *p,char *out,unsigned cap){
 if(p[0]&&p[1]==':')p+=2;
 snprintf(out,cap,"sdmc:%s",p);
}
static uint32_t be32(const unsigned char *b){return (uint32_t)b[0]<<24|(uint32_t)b[1]<<16|(uint32_t)b[2]<<8|b[3];}
static int rdat(FILE *f,uint64_t at,void *p,unsigned n){return fseek(f,(long)at,SEEK_SET)||fread(p,1,n,f)!=n?-1:0;}

/* Child box of [at, end) with this type: its payload [*ps, *pe). */
static int child(FILE *f,uint64_t at,uint64_t end,const char *type,uint64_t *ps,uint64_t *pe){
 unsigned char h[16];
 while(at+8<=end){
  if(rdat(f,at,h,8))return 0;
  uint64_t sz=be32(h),hs=8;
  if(sz==1){if(rdat(f,at+8,h+8,8))return 0;sz=(uint64_t)be32(h+8)<<32|be32(h+12);hs=16;}
  else if(sz==0)sz=end-at;
  if(sz<hs||at+sz>end)return 0;
  if(!memcmp(h+4,type,4)){*ps=at+hs;*pe=at+sz;return 1;}
  at+=sz;
 }
 return 0;
}
static void *load(FILE *f,uint64_t at,uint64_t n){
 if(n>(32u<<20))return 0;void *p=malloc(n?n:1);if(p&&rdat(f,at,p,(unsigned)n)){free(p);p=0;}return p;
}
static int bits(const unsigned char *b,unsigned *pos,unsigned n){
 unsigned v=0;for(unsigned i=0;i<n;i++,(*pos)++)v=v<<1|((b[*pos>>3]>>(7-(*pos&7)))&1);return (int)v;
}
static const int rates[13]={96000,88200,64000,48000,44100,32000,24000,22050,16000,12000,11025,8000,7350};
/* The first sound track's tables; *asc gets the AAC setup. 0 ok. */
static int mp4_open(FILE *f){
 fseek(f,0,SEEK_END);uint64_t size=(uint64_t)ftell(f);
 uint64_t ms,me,ts,te,s,e,ss,se,bs,be_;
 if(!child(f,0,size,"moov",&ms,&me))return -1;
 /* the first trak whose handler is 'soun' */
 uint64_t at=ms;int found=0;
 while(child(f,at,me,"trak",&ts,&te)){
  uint64_t ds,de,hs,he;unsigned char h[12];
  if(child(f,ts,te,"mdia",&ds,&de)&&child(f,ds,de,"hdlr",&hs,&he)&&!rdat(f,hs,h,12)&&!memcmp(h+8,"soun",4)){found=1;break;}
  at=te;
 }
 if(!found)return -1;
 uint64_t ds,de,ns_,ne,ls,le;
 if(!child(f,ts,te,"mdia",&ds,&de))return -1;
 unsigned char h[64];
 if(child(f,ds,de,"mdhd",&s,&e)&&!rdat(f,s,h,32))timescale=h[0]==1?be32(h+20):be32(h+12);
 if(!child(f,ds,de,"minf",&ns_,&ne)||!child(f,ns_,ne,"stbl",&ls,&le))return -1;
 /* stsd: mp4a and its esds (QuickTime: inside a 'wave' box) */
 if(!child(f,ls,le,"stsd",&s,&e)||rdat(f,s,h,16)||memcmp(h+12,"mp4a",4))return -1;
 uint64_t es=s+8,ee=s+8+be32(h+8);
 if(rdat(f,es,h,36))return -1;
 unsigned ver=(unsigned)(h[16]<<8|h[17]);
 a_chans=(unsigned)(h[24]<<8|h[25]);
 uint64_t cs=es+36+(ver==1?16:ver==2?36:0);
 if(!child(f,cs,ee,"esds",&ss,&se)){uint64_t ws,we;if(!child(f,cs,ee,"wave",&ws,&we)||!child(f,ws,we,"esds",&ss,&se))return -1;}
 unsigned char *d=load(f,ss,se-ss);if(!d)return -1;
 unsigned n=(unsigned)(se-ss),i=4;const unsigned char *asc=0;unsigned asc_n=0;
 while(i+2<n&&!asc){
  unsigned tag=d[i++],len=0;for(unsigned k=0;k<4&&i<n;k++){unsigned c=d[i++];len=len<<7|(c&127);if(!(c&128))break;}
  if(tag==3){i+=2;unsigned fl_=d[i++];if(fl_&0x80)i+=2;if(fl_&0x40)i+=1+d[i];if(fl_&0x20)i+=2;}
  else if(tag==4)i+=13;
  else if(tag==5){if(i+len<=n){asc=d+i;asc_n=len;}break;}
  else i+=len;
 }
 if(!asc||asc_n<2){free(d);return -1;}
 unsigned pos=0;int aot=bits(asc,&pos,5);if(aot==31)aot=32+bits(asc,&pos,6);
 int fi_=bits(asc,&pos,4),rate=fi_==15?bits(asc,&pos,24):fi_<13?rates[fi_]:0;
 int ch=bits(asc,&pos,4);
 (void)ch;(void)aot;
 unsigned long hz;unsigned char hc;int bad=!rate||NeAACDecInit2(aac,(unsigned char*)asc,asc_n,&hz,&hc)<0;
 free(d);if(bad)return -1;
 /* stts (time per sample), stsz, stsc, stco / co64 */
 if(!child(f,ls,le,"stts",&s,&e)||rdat(f,s,h,8))return -1;
 nstts=be32(h+4);if(nstts>(1u<<20))return -1;
 unsigned char *t=load(f,s+8,(uint64_t)nstts*8);if(!t&&nstts)return -1;
 stts_n=malloc(4*(nstts+1));stts_d=malloc(4*(nstts+1));
 for(unsigned k=0;k<nstts;k++){stts_n[k]=be32(t+8*k);stts_d[k]=be32(t+8*k+4);}
 free(t);delta1=nstts?stts_d[0]:1024;
 if(!child(f,ls,le,"stsz",&s,&e)||rdat(f,s,h,12))return -1;
 uint32_t fixed=be32(h+4);ns=be32(h+8);if(!ns||ns>(1u<<21))return -1;
 soff=malloc(4*ns);ssz=malloc(4*ns);if(!soff||!ssz)return -1;
 if(fixed)for(unsigned k=0;k<ns;k++)ssz[k]=fixed;
 else{unsigned char *z=load(f,s+12,(uint64_t)ns*4);if(!z)return -1;for(unsigned k=0;k<ns;k++)ssz[k]=be32(z+4*k);free(z);}
 unsigned co64=0;
 if(!child(f,ls,le,"stco",&bs,&be_)){if(!child(f,ls,le,"co64",&bs,&be_))return -1;co64=1;}
 if(rdat(f,bs,h,8))return -1;
 unsigned nch=be32(h+4);if(!nch||nch>ns)return -1;
 unsigned char *c=load(f,bs+8,(uint64_t)nch*(co64?8:4));if(!c)return -1;
 if(!child(f,ls,le,"stsc",&s,&e)||rdat(f,s,h,8)){free(c);return -1;}
 unsigned nsc=be32(h+4);unsigned char *sc=load(f,s+8,(uint64_t)nsc*12);if(!sc||!nsc){free(c);free(sc);return -1;}
 unsigned k=0,run=0;
 for(unsigned chunk=0;chunk<nch&&k<ns;chunk++){
  while(run+1<nsc&&be32(sc+12*(run+1))<=chunk+1)run++;
  unsigned spc=be32(sc+12*run+4);
  uint64_t o=co64?((uint64_t)be32(c+8*chunk)<<32|be32(c+8*chunk+4)):be32(c+4*chunk);
  for(unsigned j=0;j<spc&&k<ns;j++){soff[k]=(uint32_t)o;o+=ssz[k];k++;}
 }
 ns=k;free(c);free(sc);
 if(!timescale)timescale=(uint32_t)rate;
 return 0;
}
/* One AAC frame into apcm. 1: decoded, 0: the end, -1: error. A damaged
 * frame is skipped. */
static int aac_got(const NeAACDecFrameInfo *fi,const void *out){
 if(fi->error||!fi->samples||!fi->channels||!out)return 0;
 apcm=out;a_chans=fi->channels;apcm_n=(unsigned)(fi->samples/fi->channels);apcm_at=0;
 if(!src_rate)src_rate=(unsigned)fi->samplerate;
 return 1;
}
static int aac_frame(void){
 NeAACDecFrameInfo fi;
 if(m4a){
  for(unsigned tries=0;tries<64;tries++){
   if(cur>=ns)return 0;
   unsigned n=ssz[cur];if(n>sizeof(abuf)){cur++;continue;}
   if(rdat(af,soff[cur],abuf,n))return -1;
   cur++;void *o=NeAACDecDecode(aac,&fi,abuf,n);
   if(aac_got(&fi,o))return 1;
  }
  return -1;
 }
 for(unsigned tries=0;tries<20000;tries++){
  if(alen<8192&&!aeof){memmove(abuf,aptr,(size_t)alen);aptr=abuf;size_t g=fread(abuf+alen,1,sizeof(abuf)-(size_t)alen,af);if(!g)aeof=1;alen+=(int)g;}
  if(alen<7)return 0;
  unsigned len=((aptr[3]&3u)<<11)|(unsigned)aptr[4]<<3|aptr[5]>>5;
  if(aptr[0]!=0xff||(aptr[1]&0xf6)!=0xf0||len<7){aptr++;alen--;continue;}   /* to the next ADTS header */
  if((int)len>alen){if(aeof)return 0;aptr++;alen--;continue;}
  if(!a_begun){unsigned long hz;unsigned char hc;if(NeAACDecInit(aac,aptr,(unsigned long)alen,&hz,&hc)<0){aptr++;alen--;continue;}a_begun=1;}
  void *o=NeAACDecDecode(aac,&fi,aptr,len);
  aptr+=len;alen-=(int)len;
  if(aac_got(&fi,o))return 1;
 }
 return -1;
}

static void stereo_from(const int16_t *in,unsigned ch,unsigned n,int16_t *out){
 if(ch==1){for(unsigned i=0;i<n;i++)out[2*i]=out[2*i+1]=in[i];return;}
 if(ch==2){memmove(out,in,n*4);return;}
 for(unsigned i=0;i<n;i++){   /* FL FR (FC LFE BL BR ...): the centre and the back mixed in */
  const int16_t *s=in+i*ch;int l=s[0],r=s[1];
  if(ch>=3){l+=s[2]*181>>8;r+=s[2]*181>>8;}
  if(ch>=6){l+=s[4]>>1;r+=s[5]>>1;}
  else if(ch==4){l+=s[2]>>1;r+=s[3]>>1;l-=s[2]*181>>8;r-=s[2]*181>>8;}   /* quad: FL FR BL BR */
  l=l*3>>2;r=r*3>>2;
  out[2*i]=(int16_t)(l<-32768?-32768:l>32767?32767:l);out[2*i+1]=(int16_t)(r<-32768?-32768:r>32767?32767:r);
 }
}
/* Stereo frames at the source rate. */
static int read_src(int16_t *out,unsigned frames){
 switch(kind_now){
 case FORMAT_FLAC:case FORMAT_WAV:{
  unsigned ch=kind_now==FORMAT_FLAC?fl->channels:wv.channels;
  unsigned k=frames;if(k*ch>sizeof(mix)/2)k=(unsigned)(sizeof(mix)/2/ch);
  uint64_t n=kind_now==FORMAT_FLAC?drflac_read_pcm_frames_s16(fl,k,mix):drwav_read_pcm_frames_s16(&wv,k,mix);
  stereo_from(mix,ch,(unsigned)n,out);return (int)n;}
 case FORMAT_VORBIS:return stb_vorbis_get_samples_short_interleaved(vb,2,out,(int)frames*2);
 case FORMAT_OPUS:
  for(unsigned tries=0;tries<4;tries++){int n=op_read_stereo(op,out,(int)frames*2);if(n!=OP_HOLE)return n<0?-1:n;}
  return -1;
 case FORMAT_AAC:case FORMAT_M4A:{
  unsigned got=0;
  while(got<frames){
   if(apcm_at>=apcm_n){int r=aac_frame();if(r<0)return got?(int)got:-1;if(!r)break;}
   unsigned k=apcm_n-apcm_at;if(k>frames-got)k=frames-got;
   stereo_from(apcm+apcm_at*a_chans,a_chans,k,out+got*2);apcm_at+=k;got+=k;
  }
  return (int)got;}
 }
 return -1;
}

unsigned ext_rate(void){return out_rate;}
void ext_close(void){
 if(fl){drflac_close(fl);fl=0;}
 if(wv_on){drwav_uninit(&wv);wv_on=0;}
 if(vb){stb_vorbis_close(vb);vb=0;}
 if(op){op_free(op);op=0;}
 if(aac){NeAACDecClose(aac);aac=0;}
 a_begun=0;
 if(af){fclose(af);af=0;}
 free(soff);free(ssz);free(stts_n);free(stts_d);soff=ssz=stts_n=stts_d=0;
 kind_now=src_rate=out_rate=0;m4a=ns=cur=0;nstts=0;timescale=0;apcm_n=apcm_at=0;
}
int ext_open(const char *path,unsigned kind){
 ext_close();
 char p[600];path_sd(path,p,sizeof(p));
 unsigned ch=2;
 switch(kind){
 case FORMAT_FLAC:fl=drflac_open_file(p,0);if(!fl)return -1;src_rate=fl->sampleRate;ch=fl->channels;break;
 case FORMAT_WAV:if(!drwav_init_file(&wv,p,0))return -1;wv_on=1;src_rate=wv.sampleRate;ch=wv.channels;break;
 case FORMAT_VORBIS:{int e;vb=stb_vorbis_open_filename(p,&e,0);if(!vb)return -1;stb_vorbis_info i=stb_vorbis_get_info(vb);src_rate=i.sample_rate;ch=(unsigned)i.channels;break;}
 case FORMAT_OPUS:{int e;op=op_open_file(p,&e);if(!op)return -1;src_rate=48000;break;}
 case FORMAT_AAC:case FORMAT_M4A:{
  af=fopen(p,"rb");if(!af)return -1;setvbuf(af,0,_IOFBF,32768);
  aac=NeAACDecOpen();if(!aac){ext_close();return -1;}
  {NeAACDecConfigurationPtr c=NeAACDecGetCurrentConfiguration(aac);c->outputFormat=FAAD_FMT_16BIT;c->downMatrix=1;NeAACDecSetConfiguration(aac,c);}
  unsigned char h[12];
  if(rdat(af,0,h,12)){ext_close();return -1;}
  kind=!memcmp(h+4,"ftyp",4)?FORMAT_M4A:FORMAT_AAC;
  if(kind==FORMAT_M4A){
   if(mp4_open(af)){ext_close();return -1;}
   m4a=1;cur=0;
  }else{
   a_start=0;
   if(!memcmp(h,"ID3",3))a_start=10+((h[6]&127u)<<21|(h[7]&127u)<<14|(h[8]&127u)<<7|(h[9]&127u));
   fseek(af,0,SEEK_END);a_size=(uint32_t)ftell(af)-a_start;
   fseek(af,(long)a_start,SEEK_SET);aptr=abuf;alen=0;aeof=0;
  }
  kind_now=kind;src_rate=0;
  if(aac_frame()!=1){ext_close();return -1;}   /* the first frame: the rate (HE-AAC: twice the core's) */
  break;}
 default:return -1;
 }
 if(!src_rate||src_rate>384000||!ch||ch>8){ext_close();return -1;}
 kind_now=kind;a_ms=0;a_spf=apcm_n?apcm_n:1024;
 down=src_rate>96000?4:src_rate>48000?2:1;out_rate=src_rate/down;
 return 0;
}
int ext_read(int16_t *out,unsigned frames){
 if(!kind_now)return -1;
 if(down==1)return read_src(out,frames);
 static int16_t big[4096*2];
 if(frames*down>4096)frames=4096/down;
 int n=read_src(big,frames*down);if(n<=0)return n;
 unsigned m=(unsigned)n/down;
 for(unsigned i=0;i<m;i++){int l=0,r=0;for(unsigned k=0;k<down;k++){l+=big[2*(i*down+k)];r+=big[2*(i*down+k)+1];}
  out[2*i]=(int16_t)(l/(int)down);out[2*i+1]=(int16_t)(r/(int)down);}
 return (int)m;
}
int ext_seek_ms(uint32_t ms){
 uint64_t at=(uint64_t)ms*src_rate/1000;
 switch(kind_now){
 case FORMAT_FLAC:return drflac_seek_to_pcm_frame(fl,at)?0:-1;
 case FORMAT_WAV:return drwav_seek_to_pcm_frame(&wv,at)?0:-1;
 case FORMAT_VORBIS:return stb_vorbis_seek(vb,(unsigned)at)?0:-1;
 case FORMAT_OPUS:return op_pcm_seek(op,(ogg_int64_t)ms*48)?-1:0;
 case FORMAT_M4A:{
  uint64_t t=(uint64_t)ms*timescale/1000,acc=0;unsigned k=0;
  for(unsigned i=0;i<nstts;i++){uint64_t span=(uint64_t)stts_n[i]*stts_d[i];
   if(acc+span>t){k+=stts_d[i]?(unsigned)((t-acc)/stts_d[i]):0;break;}acc+=span;k+=stts_n[i];}
  if(k>=ns)return -1;
  cur=k;apcm_n=apcm_at=0;NeAACDecPostSeekReset(aac,-1);return 0;}
 case FORMAT_AAC:{   /* by position, from the length (its frames, counted once: headers only) */
  if(!a_ms){
   unsigned char h[7];uint64_t o=a_start;uint64_t frames=0;
   while(o+7<=(uint64_t)a_start+a_size&&!rdat(af,o,h,7)&&h[0]==0xff&&(h[1]&0xf6)==0xf0){
    unsigned len=((h[3]&3u)<<11)|(unsigned)h[4]<<3|h[5]>>5;if(len<7)break;o+=len;frames++;}
   a_ms=(uint32_t)(frames*a_spf*1000/src_rate);
   if(!a_ms)return -1;
  }
  if(ms>=a_ms)return -1;
  if(fseek(af,(long)(a_start+(uint64_t)a_size*ms/a_ms),SEEK_SET))return -1;
  aptr=abuf;alen=0;aeof=0;apcm_n=apcm_at=0;NeAACDecPostSeekReset(aac,-1);return 0;}
 }
 return -1;
}
