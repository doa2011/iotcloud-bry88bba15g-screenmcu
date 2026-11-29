#include "sense_assets.h"
#include "scene.h"
#include <assert.h>
#include <string.h>
static unsigned char pack[42],bad[42];
int main(void){
 memcpy(pack,"IOTSNS01",8);scene_put32(pack+8,sizeof(pack));pack[12]=1;
 pack[16]=SENSE_ASSET_RAIN;pack[18]=2;pack[20]=1;
 scene_put32(pack+24,36);scene_put32(pack+28,6);
 pack[36]=31;pack[38]=255;pack[39]=224;pack[40]=7;pack[41]=128;
 scene_put32(pack+32,scene_crc32(pack+36,6));
 assert(sense_assets_mount(pack,sizeof(pack)));
 sense_sprite s;assert(sense_assets_get(SENSE_ASSET_RAIN,&s)&&s.width==2&&s.height==1&&s.data==pack+36);
 assert(!sense_assets_get(0,&s));unsigned g=sense_assets_generation();
 memcpy(bad,pack,sizeof(bad));bad[40]^=1;assert(!sense_assets_mount(bad,sizeof(bad)));
 assert(!sense_assets_mount(pack,sizeof(pack)-1));assert(sense_assets_generation()==g);
 assert(sense_assets_get(SENSE_ASSET_RAIN,&s));
 sense_assets_unmount();assert(!sense_assets_get(SENSE_ASSET_RAIN,&s));
}
