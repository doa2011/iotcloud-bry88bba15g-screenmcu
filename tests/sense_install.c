#include "sense_assets.h"
#include "scene.h"
#include <assert.h>
#include <string.h>
static uint8_t nor[SENSE_NOR_BYTES];
static unsigned writes,erases;
static bool read(void *ctx,uint32_t at,void *p,size_t n){
 (void)ctx;assert(at>=SENSE_NOR_BASE&&at-SENSE_NOR_BASE<=sizeof(nor)&&n<=sizeof(nor)-(at-SENSE_NOR_BASE));
 memcpy(p,nor+at-SENSE_NOR_BASE,n);return true;
}
static bool write(void *ctx,uint32_t at,const void *p,size_t n){
 (void)ctx;assert(at>=SENSE_NOR_BASE&&n<=sizeof(nor)-(at-SENSE_NOR_BASE));
 const uint8_t *b=p;for(size_t i=0;i<n;i++)assert((nor[at-SENSE_NOR_BASE+i]&b[i])==b[i]);
 memcpy(nor+at-SENSE_NOR_BASE,p,n);writes++;return true;
}
static bool erase(void *ctx,uint32_t at,size_t n){
 (void)ctx;assert(at>=SENSE_NOR_BASE&&at<SENSE_OWNER_ADDR&&!(at&4095)&&n==4096);
 memset(nor+at-SENSE_NOR_BASE,255,n);erases++;return true;
}
static uint8_t pack[39],p[64],reply[20];
static void init(void){sense_install=(sense_install_state){.read=read,.write=write,.erase=erase};}
static void begin(bool replace){
 memset(p,0,sizeof(p));p[0]=SCREEN_MSG_SENSE;p[1]=1;p[2]=1;
 scene_put32(p+8,replace);memcpy(p+12,pack,16);scene_put32(p+28,scene_crc32(pack,sizeof(pack)));
 assert(sense_install_receive(p,32,0,false,reply)&&reply[2]==0);
}
static void prepare(void){
 for(unsigned i=0;i<10000&&sense_install.state==SENSE_INSTALL_SCAN;i++)sense_install_poll(i);
}
static void payload(void){
 assert(sense_install.state==SENSE_INSTALL_TRANSFER);
 p[2]=2;scene_put32(p+8,16);memcpy(p+12,pack+16,23);
 assert(sense_install_receive(p,35,10000,false,reply)&&reply[2]==0);
 assert(nor[0]==255);
}
static void commit(void){
 p[2]=3;assert(sense_install_receive(p,12,10001,false,reply)&&reply[2]==0);
 assert(sense_install.state==SENSE_INSTALL_READY&&!memcmp(nor,pack,sizeof(pack)));
 assert(!sense_assets_poll());assert(sense_assets_poll());
 sense_sprite sprite;assert(!sense_assets_get(SENSE_ASSET_ICON_1,&sprite));
 assert(sense_assets_poll()&&sense_assets_get(SENSE_ASSET_ICON_1,&sprite));
}
int main(void){
 memcpy(pack,"IOTSNS01",8);scene_put32(pack+8,sizeof(pack));pack[12]=1;
 pack[16]=SENSE_ASSET_ICON_1;pack[18]=1;pack[20]=1;
 scene_put32(pack+24,36);scene_put32(pack+28,3);pack[38]=255;
 scene_put32(pack+32,scene_crc32(pack+36,3));
 init();memset(nor,255,sizeof(nor));nor[sizeof(nor)-1]=0;
 begin(false);prepare();assert(sense_install.state==SENSE_INSTALL_OCCUPIED&&writes==0&&erases==0);
 begin(true);prepare();assert(sense_install.state==SENSE_INSTALL_OCCUPIED&&writes==0&&erases==0);
 /* Migrate an existing legitimate, unjournaled v1 pack. */
 memset(nor,255,sizeof(nor));memcpy(nor,pack,sizeof(pack));nor[100]=0;
 begin(true);prepare();assert(sense_install.state==SENSE_INSTALL_OCCUPIED&&erases==0);
 nor[100]=255;begin(true);prepare();assert(erases==SENSE_PAYLOAD_BYTES/4096u);
 payload();commit();
 /* New upload changes 0 to 1 and must erase, not simply program. */
 pack[36]=255;scene_put32(pack+32,scene_crc32(pack+36,3));
 begin(true);prepare();payload();commit();
 assert(erases==2u*(SENSE_PAYLOAD_BYTES/4096u));
 /* Power loss after erase/data transfer: owner remains; no valid header. */
 begin(true);prepare();payload();init();sense_assets_unmount();
 assert(memcmp(nor,"IOTSNS01",8));
 begin(true);prepare();payload();commit();
 assert(erases==4u*(SENSE_PAYLOAD_BYTES/4096u));
 /* Fresh install scans blank bank, publishes journal, needs no erase. */
 memset(nor,255,sizeof(nor));init();unsigned before=erases;
 begin(false);prepare();payload();commit();assert(erases==before);
 sense_assets_unmount();
}
