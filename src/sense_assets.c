#include "sense_assets.h"
#include "scene.h"
#include <string.h>
#define HEADER 16u
#define ENTRY 20u
static const uint8_t *pack;
static unsigned count,generation;
static uint16_t u16(const uint8_t *p){return (uint16_t)(p[0]|(uint16_t)p[1]<<8);}
void sense_assets_unmount(void){pack=NULL;count=0;++generation;}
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
 pack=p;count=c;++generation;return true;
}
bool sense_assets_get(unsigned id,sense_sprite *out){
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
