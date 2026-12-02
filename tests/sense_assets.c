#include "sense_assets.h"
#include "scene.h"
#include <assert.h>
#include <string.h>
static unsigned char pack[42],bad[42],rle[44];
static uint8_t big_pack[56+2*72000],shared[200000];
static size_t reader_size=sizeof(pack);
static unsigned calls;
static bool reader(void *ctx,uint32_t at,void *dst,size_t n){
 const uint8_t *p=ctx;
 assert(at>=0xf00000u&&at-0xf00000u<=reader_size);
 assert(n<=SENSE_READ_SLICE&&n<=reader_size-(at-0xf00000u));
 memcpy(dst,p+at-0xf00000u,n);calls++;return true;
}
int main(void){
 memcpy(pack,"IOTSNS01",8);scene_put32(pack+8,sizeof(pack));pack[12]=1;
 pack[16]=SENSE_ASSET_RAIN;pack[18]=2;pack[20]=1;
 scene_put32(pack+24,36);scene_put32(pack+28,6);
 pack[36]=31;pack[38]=255;pack[39]=224;pack[40]=7;pack[41]=128;
 scene_put32(pack+32,scene_crc32(pack+36,6));
 assert(sense_assets_mount(pack,sizeof(pack)));
 sense_sprite s;assert(sense_assets_get(SENSE_ASSET_RAIN,&s)&&s.width==2&&s.height==1&&s.data==pack+36);
 assert(!sense_assets_get(0,&s));sense_asset_diag diag;sense_assets_diagnostics(&diag);
 assert(diag.entries==1&&diag.hits==1&&diag.misses==1);
 sense_assets_frame(3);sense_assets_diagnostics(&diag);assert(diag.draws==1&&diag.tracks==3);
 unsigned g=sense_assets_generation();
 memcpy(bad,pack,sizeof(bad));bad[40]^=1;assert(!sense_assets_mount(bad,sizeof(bad)));
 assert(!sense_assets_mount(pack,sizeof(pack)-1));assert(sense_assets_generation()==g);
 assert(sense_assets_get(SENSE_ASSET_RAIN,&s));
 sense_assets_unmount();assert(!sense_assets_get(SENSE_ASSET_RAIN,&s));
 assert(!sense_assets_bind(reader,pack,UINT32_MAX-1,42));
 assert(sense_assets_bind(reader,pack,0xf00000,sizeof(pack)));
 assert(!sense_assets_get(SENSE_ASSET_RAIN,&s)&&calls==0);
 assert(!sense_assets_poll()&&calls==1);
 assert(sense_assets_poll()&&calls==2);
 assert(!sense_assets_peek(SENSE_ASSET_RAIN,&s));
 assert(!sense_assets_poll()&&calls==2);
 assert(!sense_assets_get(SENSE_ASSET_RAIN,&s)&&calls==2);
 assert(sense_assets_poll()&&calls==3);
 assert(sense_assets_get(SENSE_ASSET_RAIN,&s)&&s.data!=pack+36&&s.width==2);
 assert(sense_assets_peek(SENSE_ASSET_RAIN,&s));
 assert(!memcmp(s.data,pack+36,6)&&calls==3);
 sense_assets_select(42);assert(!sense_assets_get(SENSE_ASSET_RAIN,&s));
 assert(sense_assets_poll()&&sense_assets_get(SENSE_ASSET_RAIN,&s));
 assert(sense_assets_bind(reader,bad,0xf00000,sizeof(bad)));
 assert(!sense_assets_poll());assert(sense_assets_poll());
 assert(!sense_assets_get(SENSE_ASSET_RAIN,&s));assert(!sense_assets_poll());
 unsigned before=calls;assert(!sense_assets_get(SENSE_ASSET_RAIN,&s));
 assert(!sense_assets_poll()&&calls==before);
 sense_assets_unmount();
 /* Compressed stream: 300 identical pixels split at the 255-run boundary. */
 unsigned char raw[900];
 for(unsigned j=0;j<sizeof(raw);j+=3){raw[j]=1;raw[j+1]=2;raw[j+2]=255;}
 memcpy(rle,"IOTSNS01",8);scene_put32(rle+8,sizeof(rle));rle[12]=1;
 rle[16]=SENSE_ASSET_RAIN;rle[18]=44;rle[19]=1;rle[20]=1;rle[22]=1;
 scene_put32(rle+24,36);scene_put32(rle+28,8);scene_put32(rle+32,scene_crc32(raw,sizeof(raw)));
 rle[36]=255;rle[37]=1;rle[38]=2;rle[39]=255;rle[40]=45;rle[41]=1;rle[42]=2;rle[43]=255;
 reader_size=sizeof(rle);
 assert(sense_assets_bind(reader,rle,0xf00000,sizeof(rle)));
 assert(!sense_assets_poll()&&sense_assets_poll());
 assert(!sense_assets_get(SENSE_ASSET_RAIN,&s));
 assert(sense_assets_poll()&&sense_assets_get(SENSE_ASSET_RAIN,&s));
 assert(s.width==300&&s.height==1&&!memcmp(s.data,raw,sizeof(raw)));
 /* Overlong run must not publish any partial pixels or overwrite arena. */
 rle[40]=46;sense_assets_select(1);
 assert(!sense_assets_get(SENSE_ASSET_RAIN,&s));
 assert(!sense_assets_poll()&&!sense_assets_get(SENSE_ASSET_RAIN,&s));
 sense_assets_unmount();
 /* Two 72 KB sprites exercise offsets above 65535 and lease revocation
  * during an in-flight NOR read; no poll may write media pixels afterward. */
 memcpy(big_pack,"IOTSNS01",8);scene_put32(big_pack+8,sizeof(big_pack));big_pack[12]=2;
 for(unsigned i=0;i<2;i++){
  uint8_t *e=big_pack+16+20*i;
  e[0]=(uint8_t)(15+i);e[2]=200;e[4]=120;
  scene_put32(e+8,56+72000*i);scene_put32(e+12,72000);
  memset(big_pack+56+72000*i,0x31+i,72000);
  scene_put32(e+16,scene_crc32(big_pack+56+72000*i,72000));
 }
 reader_size=sizeof(big_pack);
 assert(sense_assets_bind(reader,big_pack,0xf00000,sizeof(big_pack)));
 assert(sense_assets_cache_claim(shared,sizeof(shared)));
 assert(!sense_assets_cache_claim(shared,sizeof(shared)));
 assert(!sense_assets_poll()&&!sense_assets_poll()&&sense_assets_poll());
 for(unsigned i=0;i<2;i++){
  assert(sense_assets_prefetch(15+i,15+i));
  assert(!sense_assets_get(15+i,&s));
  for(unsigned j=0;j<300&&!sense_assets_peek(15+i,&s);j++)sense_assets_poll();
  assert(sense_assets_peek(15+i,&s)&&s.data==shared+i*72000);
  assert(s.data[71999]==0x31+i);
 }
 assert(!sense_assets_cache_release(big_pack));
 assert(sense_assets_cache_release(shared));
 assert(!sense_assets_peek(15,&s)&&!sense_assets_peek(16,&s));
 assert(sense_assets_cache_claim(shared,sizeof(shared)));
 assert(!sense_assets_get(15,&s));assert(!sense_assets_poll());
 assert(sense_assets_cache_release(shared));
 assert(!sense_assets_prefetch(15,16));
 memset(shared,0x5a,sizeof(shared));before=calls;
 assert(!sense_assets_poll()&&calls==before&&shared[0]==0x5a);
 assert(!sense_assets_get(15,&s));assert(!sense_assets_poll()&&calls==before);
 sense_assets_unmount();
}
