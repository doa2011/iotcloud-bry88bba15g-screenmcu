#include "sense_assets.h"
#include "scene.h"
#include <string.h>
#define HEADER 16u
#define ENTRY 20u
static const uint8_t *pack;
static unsigned count,generation;
enum { BANK_OFF,BANK_HEADER,BANK_DIRECTORY,BANK_READY,BANK_FAILED };
static struct {
 sense_read_fn read;void *context;
 uint32_t base,capacity,bytes,end,received;
 unsigned state,count,index,previous,key,used,pending,loaded,decoded;
 uint8_t directory[120*ENTRY];
 uint16_t offsets[120]; /* 0 = missing, 0xffff = rejected, else arena offset+1 */
 uint8_t arena[SENSE_CACHE_BYTES];
} bank;
_Static_assert(sizeof(bank)<20000u,"Sense loader exceeds SDRAM budget");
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
 bank.key=key;bank.used=bank.pending=bank.loaded=bank.decoded=0;
 memset(bank.offsets,0,sizeof(bank.offsets));
}
static bool read_at(uint32_t at,void *dst,size_t n){
 return at<=bank.capacity&&n<=bank.capacity-at&&n<=SENSE_READ_SLICE&&
        bank.read(bank.context,bank.base+at,dst,n);
}
static bool bank_fail(void){bank.state=BANK_FAILED;return false;}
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
 uint8_t *dst=bank.arena+bank.used;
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
 bank.offsets[i]=(uint16_t)(bank.used+1);bank.used+=raw;
 bank.pending=bank.loaded=bank.decoded=0;return true;
reject:
 bank.offsets[i]=UINT16_MAX;bank.pending=bank.loaded=bank.decoded=0;return false;
}
static bool bank_get(unsigned id,sense_sprite *out){
 if(bank.state!=BANK_READY||!id||!out)return false;
 for(unsigned i=0;i<bank.count;i++){
  const uint8_t *e=bank.directory+i*ENTRY;
  if(u16(e)!=id)continue;
  unsigned off=bank.offsets[i];
  if(off==UINT16_MAX)return false;
  if(off){*out=(sense_sprite){bank.arena+off-1,u16(e+2),u16(e+4)};return true;}
  if(!bank.pending&&(unsigned)u16(e+2)*u16(e+4)*3u<=sizeof(bank.arena)-bank.used)bank.pending=i+1;
  return false;
 }
 return false;
}
bool sense_assets_get(unsigned id,sense_sprite *out){
 if(!pack)return bank_get(id,out);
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
