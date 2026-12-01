#include "sense_assets.h"
#include "scene.h"
#include <string.h>
#define HEADER 16u
#define ENTRY 20u
static const uint8_t *pack;
static unsigned count,generation;
static uint32_t hits,misses,errors,draws,tracks;
enum { BANK_OFF,BANK_HEADER,BANK_DIRECTORY,BANK_READY,BANK_FAILED };
static struct {
 sense_read_fn read;void *context;
 uint32_t base,capacity,bytes,end,received;
 unsigned state,count,index,previous,key,used,pending,loaded,decoded;
 uint8_t directory[120*ENTRY];
 uint32_t offsets[120]; /* 0 = missing, UINT32_MAX = rejected, else offset+1 */
 uint8_t arena[SENSE_CACHE_BYTES];
} bank;
_Static_assert(sizeof(bank)<20000u,"Sense loader exceeds SDRAM budget");
/* The lease lives outside bank so a NOR rebind cannot lose its owner. */
static uint8_t *shared_arena;
static size_t shared_bytes;
static void (*release_hook)(void);
void sense_assets_set_release_hook(void (*hook)(void)){release_hook=hook;}
void *sense_assets_hd_workspace(void){return shared_arena&&shared_bytes>=SENSE_HD_RGB_BYTES?shared_arena+shared_bytes-SENSE_HD_WORK_BYTES:NULL;}
static uint8_t *cache_arena(void){return shared_arena?shared_arena:bank.arena;}
static size_t cache_bytes(void){return shared_arena?shared_bytes-(sense_assets_hd_workspace()?SENSE_HD_WORK_BYTES:0):sizeof(bank.arena);}
static void cache_reset(void){
 bank.used=bank.pending=bank.loaded=bank.decoded=0;
 memset(bank.offsets,0,sizeof(bank.offsets));
}
bool sense_assets_cache_claim(void *arena,size_t bytes){
 if(!arena||bytes<SENSE_CACHE_BYTES||bytes>UINT32_MAX-1u||shared_arena)return false;
 cache_reset();shared_arena=arena;shared_bytes=bytes;++generation;return true;
}
bool sense_assets_cache_release(const void *arena){
 if(!shared_arena||shared_arena!=arena)return false;
 if(release_hook&&sense_assets_hd_workspace())release_hook();
 cache_reset();shared_arena=NULL;shared_bytes=0;++generation;return true;
}
static uint16_t u16(const uint8_t *p){return (uint16_t)(p[0]|(uint16_t)p[1]<<8);}
void sense_assets_unmount(void){pack=NULL;count=0;bank.state=BANK_OFF;++generation;}
unsigned sense_assets_generation(void){return generation;}
bool sense_assets_mount(const void *v,size_t n){
 /* Invalid replacement never displaces a working pack. */
 const uint8_t *p=v;
 if(!p||n<HEADER||n>16u*1024u*1024u||memcmp(p,"IOTSNS01",8)||scene_u32(p+8)!=n||u16(p+14))return false;
 unsigned c=u16(p+12),previous=0;
 if(!c||c>120||HEADER+c*ENTRY>n)return false;
 uint32_t end=HEADER+c*ENTRY;
 for(unsigned i=0;i<c;i++){
  const uint8_t *e=p+HEADER+i*ENTRY;
  unsigned id=u16(e),w=u16(e+2),h=u16(e+4);
  uint32_t at=scene_u32(e+8),len=scene_u32(e+12);
  if(id<=previous||id>120||!w||!h||w>480||h>480||u16(e+6)||
     at!=end||at>n||len!=w*h*3u||len>n-at||
     scene_crc32(p+at,len)!=scene_u32(e+16))return false;
  previous=id;end=at+len;
 }
 if(end!=n)return false;
 pack=p;count=c;bank.state=BANK_OFF;++generation;return true;
}
bool sense_assets_bind(sense_read_fn read,void *context,uint32_t base,uint32_t capacity){
 if(!read||capacity<HEADER||capacity>16u*1024u*1024u||base>UINT32_MAX-capacity)return false;
 pack=NULL;count=0;memset(&bank,0,sizeof(bank));
 bank.read=read;bank.context=context;bank.base=base;bank.capacity=capacity;bank.state=BANK_HEADER;
 ++generation;return true;
}
void sense_assets_select(unsigned key){
 if(bank.state==BANK_OFF||bank.key==key)return;
 bank.key=key;cache_reset();
}
static bool read_at(uint32_t at,void *dst,size_t n){
 return at<=bank.capacity&&n<=bank.capacity-at&&n<=SENSE_READ_SLICE&&
        bank.read(bank.context,bank.base+at,dst,n);
}
static bool bank_fail(void){bank.state=BANK_FAILED;++errors;return false;}
bool sense_assets_poll(void){
 if(bank.state==BANK_HEADER){
  uint8_t h[HEADER];
  if(!read_at(0,h,sizeof(h))||memcmp(h,"IOTSNS01",8)||u16(h+14))return bank_fail();
  bank.bytes=scene_u32(h+8);bank.count=u16(h+12);
  if(!bank.count||bank.count>120||bank.bytes>bank.capacity||
     bank.bytes<HEADER+bank.count*ENTRY)return bank_fail();
  bank.end=HEADER+bank.count*ENTRY;bank.state=BANK_DIRECTORY;return false;
 }
 if(bank.state==BANK_DIRECTORY){
  uint8_t *e=bank.directory+bank.index*ENTRY;
  if(!read_at(HEADER+bank.index*ENTRY,e,ENTRY))return bank_fail();
  unsigned id=u16(e),w=u16(e+2),h=u16(e+4);
  uint32_t at=scene_u32(e+8),len=scene_u32(e+12);
  unsigned codec=u16(e+6);
  if(id<=bank.previous||id>120||!w||!h||w>480||h>480||codec>1||
     at!=bank.end||at>bank.bytes||!len||len>bank.bytes-at||
     (codec==0?len!=w*h*3u:(len%4||len>=w*h*3u)))return bank_fail();
  bank.previous=id;bank.end=at+len;
  if(++bank.index==bank.count){
   if(bank.end!=bank.bytes)return bank_fail();
   bank.state=BANK_READY;return true;
  }
  return false;
 }
 if(bank.state!=BANK_READY||!bank.pending)return false;
 unsigned i=bank.pending-1;const uint8_t *e=bank.directory+i*ENTRY;
 uint32_t len=scene_u32(e+12),at=scene_u32(e+8);
 unsigned raw=u16(e+2)*u16(e+4)*3u,codec=u16(e+6);
 unsigned n=len-bank.loaded;if(n>SENSE_READ_SLICE)n=SENSE_READ_SLICE;
 uint8_t compressed[SENSE_READ_SLICE];
 uint8_t *dst=cache_arena()+bank.used;
 if(!read_at(at+bank.loaded,codec?compressed:dst+bank.loaded,n))goto reject;
 if(codec){
  for(unsigned j=0;j<n;j+=4){
   unsigned run=compressed[j];
   if(!run||run>(raw-bank.decoded)/3u)goto reject;
   while(run--){
    memcpy(dst+bank.decoded,compressed+j+1,3);bank.decoded+=3;
   }
  }
 }else bank.decoded+=n;
 bank.loaded+=n;
 if(bank.loaded<len)return false;
 if(bank.decoded!=raw||scene_crc32(dst,raw)!=scene_u32(e+16))goto reject;
 bank.offsets[i]=bank.used+1;bank.used+=raw;
 bank.pending=bank.loaded=bank.decoded=0;return true;
reject:
 ++errors;
 bank.offsets[i]=UINT32_MAX;bank.pending=bank.loaded=bank.decoded=0;return false;
}
static bool bank_get(unsigned id,sense_sprite *out,bool request){
 if(bank.state!=BANK_READY||!id||!out)return false;
 for(unsigned i=0;i<bank.count;i++){
  const uint8_t *e=bank.directory+i*ENTRY;
  if(u16(e)!=id)continue;
  unsigned off=bank.offsets[i];
  if(off==UINT32_MAX)return false;
  if(off){*out=(sense_sprite){cache_arena()+off-1,u16(e+2),u16(e+4)};return true;}
  if(request&&!bank.pending&&(unsigned)u16(e+2)*u16(e+4)*3u<=cache_bytes()-bank.used)bank.pending=i+1;
  return false;
 }
 return false;
}
bool sense_assets_prefetch(unsigned first,unsigned last){
 if(!shared_arena||pack||bank.state!=BANK_READY||!first||last>120||first>last)return false;
 if(bank.pending)return true;
 for(unsigned id=first;id<=last;id++){
  sense_sprite sprite;
  (void)bank_get(id,&sprite,true);
  if(bank.pending)return true;
 }
 return false;
}
static bool asset_get(unsigned id,sense_sprite *out,bool request){
 if(!pack)return bank_get(id,out,request);
 if(!pack||!out||!id)return false;
 unsigned lo=0,hi=count;
 while(lo<hi){
  unsigned mid=lo+(hi-lo)/2;const uint8_t *e=pack+HEADER+mid*ENTRY;
  unsigned key=u16(e);
  if(key<id)lo=mid+1;
  else if(key>id)hi=mid;
  else {*out=(sense_sprite){pack+scene_u32(e+8),u16(e+2),u16(e+4)};return true;}
 }
 return false;
}

bool sense_assets_get(unsigned id,sense_sprite *out){
 bool ok=asset_get(id,out,true);if(ok)++hits;else ++misses;return ok;
}
bool sense_assets_peek(unsigned id,sense_sprite *out){return asset_get(id,out,false);}
void sense_assets_diagnostics(sense_asset_diag *d){
 *d=(sense_asset_diag){pack?BANK_READY:bank.state,pack?count:bank.count,bank.used,hits,misses,errors,draws,tracks};
}
void sense_assets_frame(unsigned n){++draws;tracks=n;}
void sense_assets_tracks(unsigned n){tracks=n;}

sense_install_state sense_install;
bool sense_install_busy(void){return sense_install.state>=SENSE_INSTALL_TRANSFER;}
void sense_install_cancel(void){if(sense_install_busy())sense_install.state=SENSE_INSTALL_INVALID;}
static uint32_t install_crc(uint32_t crc,const uint8_t *p,size_t n){
 while(n--){crc^=*p++;for(unsigned i=0;i<8;i++)crc=(crc>>1)^((0u-(crc&1u))&0xedb88320u);}
 return crc;
}
/* Unique ownership record: created only after a complete blank scan or a
 * structurally valid legacy pack with its whole unused tail verified blank.
 * The journal survives interrupted erases of the data area. */
static const uint8_t sense_owner[16]={'I','O','T','S','N','S','-','O','W','N','E','D','-','0','1','!'};
static bool blank(const uint8_t *p,size_t n){while(n--)if(*p++!=255)return false;return true;}
static bool install_directory(sense_install_state *s,const uint8_t *header){
 if(memcmp(header,"IOTSNS01",8)||u16(header+14))return false;
 uint32_t total=scene_u32(header+8);unsigned count=u16(header+12),previous=0;
 if(!count||count>120||total<16u+count*20u||total>SENSE_PAYLOAD_BYTES)return false;
 uint32_t end=16u+count*20u;
 for(unsigned i=0;i<count;i++){
  uint8_t e[20];
  if(!s->read(s->context,SENSE_NOR_BASE+16u+i*20u,e,sizeof(e)))return false;
  unsigned id=u16(e),w=u16(e+2),h=u16(e+4),codec=u16(e+6);
  uint32_t at=scene_u32(e+8),len=scene_u32(e+12);
  if(id<=previous||id>120||!w||!h||w>480||h>480||codec>1||at!=end||
     at>total||!len||len>total-at||(codec==0?len!=w*h*3u:(len%4||len>=w*h*3u)))return false;
  previous=id;end=at+len;
 }
 return end==total;
}
static bool owner_publish(sense_install_state *s){
 uint8_t check[16];
 return s->write(s->context,SENSE_OWNER_ADDR,sense_owner,sizeof(sense_owner))&&
        s->read(s->context,SENSE_OWNER_ADDR,check,sizeof(check))&&!memcmp(check,sense_owner,sizeof(check));
}
static void start_transfer(sense_install_state *s,uint32_t now){
 sense_assets_unmount();
 s->state=SENSE_INSTALL_TRANSFER;
 s->last_progress_ms=now;
}
void sense_install_poll(uint32_t now){
 sense_install_state *s=&sense_install;
 if(!sense_install_busy())return;
 /* Uploads have no wall-clock lifetime. The lease expires only after this
  * long without a successfully programmed, read-back-verified chunk. This
  * permits arbitrarily large/slow uploads while acknowledged progress
  * continues, but still releases abandoned sessions deterministically. */
 if(s->state==SENSE_INSTALL_TRANSFER){
  if((uint32_t)(now-s->last_progress_ms)>=SENSE_TRANSFER_IDLE_TIMEOUT_MS)
   s->state=SENSE_INSTALL_TIMEOUT;
  return;
 }
 if(s->state!=SENSE_INSTALL_SCAN)return;
 if((int32_t)(now-s->deadline)>=0){s->state=SENSE_INSTALL_TIMEOUT;return;}
 uint8_t check[256];
 if(s->erasing){
  if(s->scanned==SENSE_PAYLOAD_BYTES){start_transfer(s,now);return;}
  if(s->scanned==s->erase_until){
   if(!s->erase||!s->erase(s->context,SENSE_NOR_BASE+s->scanned,SENSE_NOR_SECTOR)){s->state=SENSE_INSTALL_IO;return;}
   s->erase_until+=SENSE_NOR_SECTOR;
   return;
  }
  if(!s->read(s->context,SENSE_NOR_BASE+s->scanned,check,sizeof(check))||!blank(check,sizeof(check))){
   s->state=SENSE_INSTALL_IO;return;
  }
  s->scanned+=sizeof(check);
  return;
 }
 if(s->scanned<SENSE_NOR_BYTES){
  unsigned n=SENSE_NOR_BYTES-s->scanned;
  if(n>sizeof(check))n=sizeof(check);
  if(!s->read(s->context,SENSE_NOR_BASE+s->scanned,check,n)){s->state=SENSE_INSTALL_IO;return;}
  if(!blank(check,n)){s->state=SENSE_INSTALL_OCCUPIED;return;}
  s->scanned+=n;
  return;
 }
 if(!owner_publish(s)){s->state=SENSE_INSTALL_IO;return;}
 if(s->replacing){
  sense_assets_unmount();s->erasing=true;s->scanned=s->erase_until=0;
  s->deadline=now+300000u;
 }else start_transfer(s,now);
}
/* Begin offset 0: only blank install. Begin offset 1: explicit replacement,
 * only with a verified ownership journal or validated legacy Sense header
 * and blank tail. Unknown NOR contents are never erased. */
bool sense_install_receive(const uint8_t *p,size_t n,uint32_t now,bool blocked,uint8_t reply[20]){
 sense_install_state *s=&sense_install;
 if(n<12||p[0]!=SCREEN_MSG_SENSE||p[1]!=1||p[2]>4||p[3])return false;
 unsigned op=p[2];bool ok=false;uint32_t off=scene_u32(p+8);
 if(op==0&&n==12)ok=true;
 else if(op==4&&n==12){sense_install_cancel();ok=true;}
 else if(!blocked&&op==1&&n==32&&off<=1&&!sense_install_busy()&&s->read&&s->write&&
         !memcmp(p+12,"IOTSNS01",8)&&!u16(p+26)){
  uint32_t total=scene_u32(p+20);unsigned count=u16(p+24);
  if(count&&count<=120&&total>=16u+count*20u&&total<=SENSE_PAYLOAD_BYTES){
   memcpy(s->header,p+12,16);s->total=total;s->received=16;s->expected=scene_u32(p+28);
   s->crc=install_crc(~0u,s->header,16);s->scanned=s->erase_until=0;
   s->erasing=s->replacing=false;s->deadline=now+300000u;
   s->state=SENSE_INSTALL_SCAN;ok=true;
   if(off==1){
    uint8_t owner[16],old[16];
    if(!s->erase||!s->read(s->context,SENSE_OWNER_ADDR,owner,sizeof(owner))||
       !s->read(s->context,SENSE_NOR_BASE,old,sizeof(old)))s->state=SENSE_INSTALL_IO;
    else if(!memcmp(owner,sense_owner,sizeof(owner))){
     sense_assets_unmount();s->erasing=true;s->replacing=true;
    }else if(!blank(owner,sizeof(owner)))s->state=SENSE_INSTALL_OCCUPIED;
    else if(!blank(old,sizeof(old))){
     if(install_directory(s,old)){s->replacing=true;s->scanned=scene_u32(old+8);}
     else s->state=SENSE_INSTALL_OCCUPIED;
    }
   }
  }
 }else if(!blocked&&op==2&&s->state==SENSE_INSTALL_TRANSFER&&n>12&&n<=524&&
          off==s->received&&off<=s->total&&n-12<=s->total-off){
  uint8_t check[512];size_t bytes=n-12;
  if(s->write(s->context,SENSE_NOR_BASE+off,p+12,bytes)&&
     s->read(s->context,SENSE_NOR_BASE+off,check,bytes)&&!memcmp(check,p+12,bytes)){
   s->crc=install_crc(s->crc,check,bytes);s->received+=(uint32_t)bytes;
   s->last_progress_ms=now;ok=true;
  }else s->state=SENSE_INSTALL_IO;
 }else if(!blocked&&op==3&&n==12&&s->state==SENSE_INSTALL_TRANSFER&&s->received==s->total){
  if(~s->crc==s->expected&&install_directory(s,s->header)){
   uint8_t check[16];
   /* Publish size/count first, then magic; journal remains intact. */
   ok=s->write(s->context,SENSE_NOR_BASE+8,s->header+8,8)&&
      s->write(s->context,SENSE_NOR_BASE,s->header,8)&&
      s->read(s->context,SENSE_NOR_BASE,check,16)&&!memcmp(check,s->header,16);
   s->state=ok?SENSE_INSTALL_READY:SENSE_INSTALL_IO;
   if(ok)sense_assets_bind(s->read,s->context,SENSE_NOR_BASE,SENSE_NOR_BYTES);
  }else s->state=SENSE_INSTALL_INVALID;
 }
 memset(reply,0,20);reply[0]=SCREEN_MSG_SENSE_STATUS;reply[1]=1;reply[2]=ok?0:1;reply[3]=s->state;
 scene_put32(reply+4,scene_u32(p+4));scene_put32(reply+8,s->received);
 scene_put32(reply+12,s->expected);scene_put32(reply+16,s->scanned);
 return true;
}
