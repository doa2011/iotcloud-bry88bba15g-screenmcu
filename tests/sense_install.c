#include "sense_assets.h"
#include "scene.h"
#include <assert.h>
#include <string.h>
static uint8_t nor[SENSE_NOR_BYTES];
static unsigned writes;
static bool read(void *ctx,uint32_t at,void *p,size_t n){
 (void)ctx;assert(at>=SENSE_NOR_BASE&&at-SENSE_NOR_BASE<=sizeof(nor)&&n<=sizeof(nor)-(at-SENSE_NOR_BASE));
 memcpy(p,nor+at-SENSE_NOR_BASE,n);return true;
}
static bool write(void *ctx,uint32_t at,const void *p,size_t n){
 (void)ctx;assert(at>=SENSE_NOR_BASE&&n<=sizeof(nor)-(at-SENSE_NOR_BASE));
 const uint8_t *b=p;for(size_t i=0;i<n;i++)assert((nor[at-SENSE_NOR_BASE+i]&b[i])==b[i]);
 memcpy(nor+at-SENSE_NOR_BASE,p,n);writes++;return true;
}
int main(void){
 uint8_t pack[39]={0},p[64]={SCREEN_MSG_SENSE,1,1},reply[20];
 memcpy(pack,"IOTSNS01",8);scene_put32(pack+8,sizeof(pack));pack[12]=1;
 pack[16]=SENSE_ASSET_ICON_1;pack[18]=1;pack[20]=1;
 scene_put32(pack+24,36);scene_put32(pack+28,3);pack[38]=255;
 scene_put32(pack+32,scene_crc32(pack+36,3));
 memcpy(p+12,pack,16);scene_put32(p+28,scene_crc32(pack,sizeof(pack)));
 sense_install=(sense_install_state){.read=read,.write=write};
 memset(nor,255,sizeof(nor));nor[sizeof(nor)-1]=0;
 assert(sense_install_receive(p,32,0,false,reply)&&reply[2]==0);
 for(unsigned i=0;i<SENSE_NOR_BYTES/256;i++)sense_install_poll(i);
 assert(sense_install.state==SENSE_INSTALL_OCCUPIED&&writes==0);
 memset(nor,255,sizeof(nor));
 assert(sense_install_receive(p,32,5000,false,reply)&&reply[2]==0);
 for(unsigned i=0;i<SENSE_NOR_BYTES/256;i++)sense_install_poll(5000+i);
 assert(sense_install.state==SENSE_INSTALL_TRANSFER&&writes==0);
 p[2]=2;scene_put32(p+8,16);memcpy(p+12,pack+16,23);
 assert(sense_install_receive(p,35,10000,false,reply)&&reply[2]==0);
 assert(nor[0]==255&&writes==1);
 p[2]=3;assert(sense_install_receive(p,12,10001,false,reply)&&reply[2]==0);
 assert(sense_install.state==SENSE_INSTALL_READY&&!memcmp(nor,pack,sizeof(pack)));
 assert(!sense_assets_poll());assert(sense_assets_poll());
 sense_sprite sprite;assert(!sense_assets_get(SENSE_ASSET_ICON_1,&sprite));
 assert(sense_assets_poll()&&sense_assets_get(SENSE_ASSET_ICON_1,&sprite));
 sense_assets_unmount();
}
