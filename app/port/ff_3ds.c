/* halimj, 2026. GPL-3.0-or-later.
 * (gbamp3's player/port/ff_3ds.c, as gbavideo's: CREATE_LINKMAP is a no-op.)
 * gbamp3 on the 3DS: the FatFs functions the player calls (gbaSD's ff.h,
 * unchanged), done with the 3DS's own SD card access (FS:USER, the SDMC
 * archive) instead of FatFs, which needs the card's sectors.
 *
 * - Paths: "0:/gbamp3/..." is "/gbamp3/..." on the SD card (UTF-8 -> UTF-16).
 * - Files: the FS handle in FIL.clust; reads under 512 bytes go through
 *   FIL.buf (one 512-byte window, FIL.sect = its offset + 1).
 * - Folders: entry N is DIR.dptr / 32, as folder.c counts places. The folder
 *   is read once into a listing (kept for the last few folders, dropped
 *   when something in it changes), so any entry is found at once. DIR keeps
 *   the folder as a number (obj.c_ofs) into a table of paths; obj.sclust is
 *   0 and the volume's fs_type 0, so folder.c's FAT sector paths (pass_raw)
 *   step aside and it reads through f_readdir.
 * - FILINFO.fclust: the entry's number + 2 (never 0), for f_open_entry. */
#include <3ds.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ff.h"
#include "diskio.h"

static FS_Archive sd;
static unsigned mounted;
static FATFS *vol;

/* ---- paths ---- */
#define PATHS 512
static char *paths[PATHS];
static unsigned path_n,path_next;
static const char *bare(const char *p){if(p[0]=='0'&&p[1]==':')p+=2;return *p?p:"/";}
static unsigned path_id(const char *p){
 for(unsigned i=0;i<path_n;i++)if(!strcmp(paths[i],p))return i;
 unsigned i=path_n<PATHS?path_n++:(path_next++%PATHS);   /* full: the oldest goes */
 free(paths[i]);paths[i]=strdup(p);return i;
}
static void join(char *out,unsigned cap,const char *dir,const char *name){
 unsigned n=strlen(dir);if(n&&dir[n-1]=='/')n--;
 snprintf(out,cap,"%.*s/%s",(int)n,dir,name);
}
static uint16_t wpath[512];
static FS_Path fspath(const char *p){
 ssize_t n=utf8_to_utf16(wpath,(const uint8_t*)bare(p),511);
 if(n<0)n=0;wpath[n]=0;
 return fsMakePath(PATH_UTF16,wpath);
}
static FS_Path fspath2(const char *p,uint16_t *buf){
 ssize_t n=utf8_to_utf16(buf,(const uint8_t*)bare(p),511);
 if(n<0)n=0;buf[n]=0;
 return fsMakePath(PATH_UTF16,buf);
}

/* ---- folder listings ---- */
struct Entry {char *name;FSIZE_t size;BYTE attr;};
#define LISTS 6
static struct {unsigned id,n,used,valid;struct Entry *e;char *names;} lists[LISTS];
static unsigned lru;
static BYTE attr_of(u32 a){
 BYTE r=0;
 if(a&FS_ATTRIBUTE_DIRECTORY)r|=AM_DIR;
 if(a&FS_ATTRIBUTE_HIDDEN)r|=AM_HID;
 if(a&FS_ATTRIBUTE_ARCHIVE)r|=AM_ARC;
 if(a&FS_ATTRIBUTE_READ_ONLY)r|=AM_RDO;
 return r;
}
static void drop_list(unsigned i){free(lists[i].e);free(lists[i].names);lists[i].e=0;lists[i].names=0;lists[i].valid=0;}
/* Something in folder `dir` changed (bare or "0:" path): its listing goes. */
static void changed_dir(const char *dir){
 dir=bare(dir);
 for(unsigned i=0;i<LISTS;i++)if(lists[i].valid){
  const char *p=bare(paths[lists[i].id]);
  if(!strcmp(p,dir))drop_list(i);}
}
static void changed_path(const char *path){
 char d[512];const char *b=bare(path);unsigned n=strlen(b);
 while(n&&b[n-1]=='/')n--;
 while(n&&b[n-1]!='/')n--;
 if(n>1)n--;   /* "/a/b" -> "/a"; "/b" -> "/" */
 if(n>=sizeof d)return;
 memcpy(d,b,n);d[n]=0;if(!n)strcpy(d,"/");
 changed_dir(d);
}
static int load_list(unsigned id){
 for(unsigned i=0;i<LISTS;i++)if(lists[i].valid&&lists[i].id==id){lists[i].used=++lru;return (int)i;}
 unsigned s=0;
 for(unsigned i=1;i<LISTS;i++)if(!lists[i].valid||(lists[s].valid&&lists[i].used<lists[s].used))s=i;
 if(lists[s].valid)drop_list(s);
 Handle h;
 if(R_FAILED(FSUSER_OpenDirectory(&h,sd,fspath(paths[id]))))return -1;
 static FS_DirectoryEntry buf[32];
 unsigned n=0,cap=0,bytes=0,bcap=0;struct Entry *e=0;char *names=0;
 for(;;){
  u32 got=0;
  if(R_FAILED(FSDIR_Read(h,&got,32,buf))||!got)break;
  for(u32 k=0;k<got;k++){
   uint8_t u8[FF_LFN_BUF*3+4];
   ssize_t len=utf16_to_utf8(u8,buf[k].name,sizeof u8-1);
   if(len<=0)continue;
   if(len>FF_LFN_BUF)continue;   /* (FatFs could not show it either) */
   u8[len]=0;
   if(n==cap){cap=cap?cap*2:64;e=realloc(e,cap*sizeof *e);}
   if(bytes+len+1>bcap){bcap=bcap?bcap*2:4096;while(bcap<bytes+len+1)bcap*=2;names=realloc(names,bcap);}
   memcpy(names+bytes,u8,len+1);
   e[n].name=(char*)(uintptr_t)bytes;e[n].size=buf[k].fileSize;e[n].attr=attr_of(buf[k].attributes);
   bytes+=len+1;n++;
  }
 }
 FSDIR_Close(h);
 for(unsigned i=0;i<n;i++)e[i].name=names+(uintptr_t)e[i].name;
 lists[s].id=id;lists[s].n=n;lists[s].e=e;lists[s].names=names;lists[s].valid=1;lists[s].used=++lru;
 return (int)s;
}

/* ---- volume ---- */
FRESULT f_mount(FATFS *fs,const TCHAR *path,BYTE opt){
 (void)path;(void)opt;
 if(!fs){vol=0;return FR_OK;}
 if(!mounted){
  if(R_FAILED(FSUSER_OpenArchive(&sd,ARCHIVE_SDMC,fsMakePath(PATH_EMPTY,""))))return FR_NOT_READY;
  mounted=1;
 }
 memset(fs,0,sizeof *fs);fs->fs_type=0;fs->csize=1;fs->id=1;
 vol=fs;
 return FR_OK;
}
static FATFS none;
static FATFS *volume(void){return vol?vol:&none;}

/* ---- files ---- */
#define OPEN_MARK 0x3D5   /* FIL.obj.id of an open file */
static FRESULT open_path(FIL *fp,const char *path,BYTE mode){
 /* FatFs lets a file that was only read be opened again without f_close
  * (folder.c's track reads): its 3DS handle is closed here. */
 if(fp->obj.id==OPEN_MARK&&fp->obj.fs==volume()&&fp->clust)FSFILE_Close((Handle)fp->clust);
 memset(&fp->obj,0,sizeof fp->obj);fp->flag=0;fp->err=0;fp->fptr=0;fp->clust=0;fp->sect=0;
 if(!mounted)return FR_NOT_READY;
 FS_Path p=fspath(path);
 u32 flags=0;
 if(mode&FA_READ)flags|=FS_OPEN_READ;
 if(mode&(FA_WRITE|FA_CREATE_NEW|FA_CREATE_ALWAYS|FA_OPEN_ALWAYS))flags|=FS_OPEN_WRITE;
 Handle h;
 if(mode&FA_CREATE_NEW){
  if(R_SUCCEEDED(FSUSER_OpenFile(&h,sd,p,FS_OPEN_READ,0))){FSFILE_Close(h);return FR_EXIST;}
 }
 int made=0;
 if(R_FAILED(FSUSER_OpenFile(&h,sd,p,flags,0))){
  if(!(mode&(FA_CREATE_NEW|FA_CREATE_ALWAYS|FA_OPEN_ALWAYS)))return FR_NO_FILE;
  if(R_FAILED(FSUSER_OpenFile(&h,sd,p,flags|FS_OPEN_CREATE,0)))return FR_NO_PATH;
  made=1;
 }
 u64 size=0;
 if(mode&FA_CREATE_ALWAYS){FSFILE_SetSize(h,0);made=1;}
 else FSFILE_GetSize(h,&size);
 if(made)changed_path(path);
 unsigned hash=2166136261u;for(const char *s=bare(path);*s;s++)hash=(hash^(unsigned char)*s)*16777619u;
 fp->obj.fs=volume();fp->obj.id=OPEN_MARK;fp->obj.sclust=hash|1;fp->obj.objsize=size;
 fp->clust=(DWORD)h;fp->flag=mode;
 if((mode&FA_OPEN_APPEND)==FA_OPEN_APPEND)fp->fptr=size;
 /* FIL.dir_sect: the folder's number, to drop its listing when written */
 {char d[512];strncpy(d,bare(path),sizeof d-1);d[sizeof d-1]=0;char *q=strrchr(d,'/');if(q){if(q==d)q[1]=0;else *q=0;}fp->dir_sect=path_id(d);}
 return FR_OK;
}
FRESULT f_open(FIL *fp,const TCHAR *path,BYTE mode){return open_path(fp,path,mode);}
FRESULT f_open_entry(FIL *fp,const DIR *parent,const FILINFO *fno){
 if(!parent->obj.fs)return FR_INVALID_OBJECT;
 char p[600];join(p,sizeof p,paths[parent->obj.c_ofs],fno->fname);
 return open_path(fp,p,FA_READ);
}
FRESULT f_close(FIL *fp){
 if(!fp->obj.fs)return FR_INVALID_OBJECT;
 FSFILE_Close((Handle)fp->clust);fp->obj.id=0;
 if(fp->flag&0x40)changed_dir(paths[fp->dir_sect]);   /* written: sizes changed */
 fp->obj.fs=0;return FR_OK;
}
FRESULT f_read(FIL *fp,void *buff,UINT btr,UINT *br){
 *br=0;if(!fp->obj.fs)return FR_INVALID_OBJECT;
 if(fp->fptr>=fp->obj.objsize)return FR_OK;
 if(btr>fp->obj.objsize-fp->fptr)btr=(UINT)(fp->obj.objsize-fp->fptr);
 BYTE *d=buff;
 while(btr){
  if(btr>=512){
   u32 n=0;if(R_FAILED(FSFILE_Read((Handle)fp->clust,&n,fp->fptr,d,btr)))return FR_DISK_ERR;
   fp->fptr+=n;*br+=n;return FR_OK;
  }
  FSIZE_t w=fp->fptr&~(FSIZE_t)511;
  if(fp->sect!=(LBA_t)(w+1)){
   u32 n=0;if(R_FAILED(FSFILE_Read((Handle)fp->clust,&n,w,fp->buf,512)))return FR_DISK_ERR;
   fp->sect=(LBA_t)(w+1);
  }
  unsigned o=(unsigned)(fp->fptr-w),k=512-o;if(k>btr)k=btr;
  memcpy(d,fp->buf+o,k);d+=k;btr-=k;fp->fptr+=k;*br+=k;
 }
 return FR_OK;
}
FRESULT f_write(FIL *fp,const void *buff,UINT btw,UINT *bw){
 *bw=0;if(!fp->obj.fs)return FR_INVALID_OBJECT;
 if(!(fp->flag&FA_WRITE))return FR_DENIED;
 u32 n=0;
 if(btw&&R_FAILED(FSFILE_Write((Handle)fp->clust,&n,fp->fptr,buff,btw,0)))return FR_DISK_ERR;
 fp->sect=0;fp->fptr+=n;*bw=n;if(fp->fptr>fp->obj.objsize)fp->obj.objsize=fp->fptr;
 fp->flag|=0x40;
 return FR_OK;
}
FRESULT f_lseek(FIL *fp,FSIZE_t ofs){
 if(!fp->obj.fs)return FR_INVALID_OBJECT;
 if(ofs==CREATE_LINKMAP)return FR_OK;   /* (no clusters here: every seek is fast) */
 if(ofs>fp->obj.objsize&&!(fp->flag&FA_WRITE))ofs=fp->obj.objsize;
 fp->fptr=ofs;return FR_OK;
}
FRESULT f_truncate(FIL *fp){
 if(!fp->obj.fs)return FR_INVALID_OBJECT;
 if(R_FAILED(FSFILE_SetSize((Handle)fp->clust,fp->fptr)))return FR_DISK_ERR;
 fp->obj.objsize=fp->fptr;fp->sect=0;fp->flag|=0x40;return FR_OK;
}
FRESULT f_sync(FIL *fp){
 if(!fp->obj.fs)return FR_INVALID_OBJECT;
 return R_SUCCEEDED(FSFILE_Flush((Handle)fp->clust))?FR_OK:FR_DISK_ERR;
}
FRESULT f_expand(FIL *fp,FSIZE_t fsz,BYTE opt){
 (void)opt;if(!fp->obj.fs)return FR_INVALID_OBJECT;
 return R_SUCCEEDED(FSFILE_SetSize((Handle)fp->clust,fsz))?(fp->obj.objsize=fsz,FR_OK):FR_DENIED;
}

/* ---- folders ---- */
static FRESULT open_dir(DIR *dp,const char *path){
 memset(dp,0,sizeof *dp);
 if(!mounted)return FR_NOT_READY;
 const char *b=bare(path);char p[512];strncpy(p,b,sizeof p-1);p[sizeof p-1]=0;
 unsigned n=strlen(p);while(n>1&&p[n-1]=='/')p[--n]=0;
 unsigned id=path_id(p);
 if(load_list(id)<0)return FR_NO_PATH;
 dp->obj.fs=volume();dp->obj.id=1;dp->obj.sclust=0;dp->obj.c_ofs=id;
 dp->dptr=0;dp->sect=1;dp->clust=0;dp->blk_ofs=0xffffffff;
 return FR_OK;
}
FRESULT f_opendir(DIR *dp,const TCHAR *path){return open_dir(dp,path);}
FRESULT f_opendir_entry(DIR *dp,const DIR *parent,const FILINFO *fno){
 if(!parent->obj.fs)return FR_INVALID_OBJECT;
 char p[600];join(p,sizeof p,paths[parent->obj.c_ofs],fno->fname);
 return open_dir(dp,p);
}
FRESULT f_closedir(DIR *dp){dp->obj.fs=0;return FR_OK;}
FRESULT f_readdir(DIR *dp,FILINFO *fno){
if(!dp->obj.fs)return FR_INVALID_OBJECT;
 if(!fno){dp->dptr=0;dp->sect=1;return FR_OK;}
 int s=load_list(dp->obj.c_ofs);
 if(s<0)return FR_DISK_ERR;
 unsigned i=dp->dptr/32;
 memset(fno,0,offsetof(FILINFO,altname));fno->altname[0]=0;
 if(i>=lists[s].n){fno->fname[0]=0;dp->sect=0;return FR_OK;}
 const struct Entry *e=&lists[s].e[i];
 strcpy(fno->fname,e->name);
 fno->fsize=e->attr&AM_DIR?0:e->size;fno->fattrib=e->attr;
#if GBASD_FF_OPEN_ENTRY
 fno->fclust=i+2;fno->fstat=0;
#endif
 dp->dptr=(i+1)*32;dp->sect=1;
 return FR_OK;
}

/* ---- names ---- */
FRESULT f_stat(const TCHAR *path,FILINFO *fno){
 if(!mounted)return FR_NOT_READY;
 const char *b=bare(path);
 if(!strcmp(b,"/"))return FR_INVALID_NAME;   /* (as FatFs: the root has no entry) */
 FS_Path p=fspath(path);Handle h;
 BYTE attr=0;u64 size=0;
 if(R_SUCCEEDED(FSUSER_OpenFile(&h,sd,p,FS_OPEN_READ,0))){FSFILE_GetSize(h,&size);FSFILE_Close(h);attr=AM_ARC;}
 else if(R_SUCCEEDED(FSUSER_OpenDirectory(&h,sd,p))){FSDIR_Close(h);attr=AM_DIR;}
 else return FR_NO_FILE;
 if(fno){
  memset(fno,0,offsetof(FILINFO,altname));fno->altname[0]=0;
  const char *n=strrchr(b,'/');n=n?n+1:b;
  strncpy(fno->fname,n,FF_LFN_BUF);fno->fname[FF_LFN_BUF]=0;
  fno->fsize=size;fno->fattrib=attr;
 }
 return FR_OK;
}
FRESULT f_unlink(const TCHAR *path){
 if(!mounted)return FR_NOT_READY;
 FS_Path p=fspath(path);
 if(R_FAILED(FSUSER_DeleteFile(sd,p))){
  Handle h;if(R_FAILED(FSUSER_OpenDirectory(&h,sd,p)))return FR_NO_FILE;
  FS_DirectoryEntry e;u32 got=0;FSDIR_Read(h,&got,1,&e);FSDIR_Close(h);
  if(got)return FR_DENIED;   /* FatFs removes empty folders only */
  if(R_FAILED(FSUSER_DeleteDirectory(sd,p)))return FR_DENIED;
 }
 changed_path(path);return FR_OK;
}
FRESULT f_rename(const TCHAR *path_old,const TCHAR *path_new){
 if(!mounted)return FR_NOT_READY;
 static uint16_t w2[512];
 FS_Path a=fspath(path_old),b=fspath2(path_new,w2);Handle h;
 if(R_SUCCEEDED(FSUSER_OpenFile(&h,sd,b,FS_OPEN_READ,0))){FSFILE_Close(h);return FR_EXIST;}
 if(R_SUCCEEDED(FSUSER_OpenDirectory(&h,sd,b))){FSDIR_Close(h);return FR_EXIST;}
 if(R_FAILED(FSUSER_RenameFile(sd,a,sd,b))&&R_FAILED(FSUSER_RenameDirectory(sd,a,sd,b)))return FR_NO_FILE;
 changed_path(path_old);changed_path(path_new);return FR_OK;
}
FRESULT f_mkdir(const TCHAR *path){
 if(!mounted)return FR_NOT_READY;
 FS_Path p=fspath(path);Handle h;
 if(R_SUCCEEDED(FSUSER_OpenDirectory(&h,sd,p))){FSDIR_Close(h);return FR_EXIST;}
 if(R_SUCCEEDED(FSUSER_OpenFile(&h,sd,p,FS_OPEN_READ,0))){FSFILE_Close(h);return FR_EXIST;}
 if(R_FAILED(FSUSER_CreateDirectory(sd,p,0)))return FR_NO_PATH;
 changed_path(path);return FR_OK;
}
FRESULT f_chmod(const TCHAR *path,BYTE attr,BYTE mask){(void)path;(void)attr;(void)mask;return FR_OK;}
FRESULT f_utime(const TCHAR *path,const FILINFO *fno){(void)path;(void)fno;return FR_OK;}

/* ---- gbaSD's FAT helpers: nothing to do on the 3DS's own file system ---- */
int exfat_repair_dir(FATFS *fs,const TCHAR *path,int with_parents){(void)fs;(void)path;(void)with_parents;return 0;}
int gbasd_alloc_hint(FATFS *fs,const TCHAR *path){(void)fs;(void)path;return 0;}
void disk_index_writes(unsigned on){(void)on;}
void disk_ram_write(int on){(void)on;}
DRESULT disk_read(BYTE d,BYTE *b,LBA_t s,UINT n){(void)d;(void)b;(void)s;(void)n;return RES_ERROR;}
