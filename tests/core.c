#include "screen.h"
#include "ota.h"
#include "screen_link.h"
#include "runtime.h"
#include "sense_assets.h"
#include <string.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
static screen_model m;
static screen_runtime preview;
static uint8_t receipt[44];static unsigned replies;
static bool preview_send(void *ctx,const char *p,size_t n){
 (void)ctx;size_t bytes=sizeof(receipt);uint32_t session,seq;
 if(screen_link_decode(p,n-2,&session,&seq,receipt,&bytes)&&bytes==44&&receipt[0]==SCREEN_MSG_SENSE_STATUS)++replies;
 return true;
}
static void feed_preview(const uint8_t *p,size_t n,uint32_t now){
 char wire[1536];static uint32_t seq;
 size_t len=screen_link_encode(wire,sizeof(wire),preview.caps.session,++seq,p,n);
 assert(len);screen_runtime_feed(&preview,wire,len,now);
}
static void check_preview(void){
 screen_runtime_init(&preview);preview.send=preview_send;
 preview.caps=(screen_caps){.session=42,.capabilities=SCREEN_CAP_SENSE_INSTALL|SCREEN_CAP_SERVICES,.ready=true};
 preview.model.asleep=false;preview.model.page=0;
 uint8_t weather[353]={SC_MSG_WEATHER,0x11};scene_put32(weather+6,1800);
 memcpy(weather+92,"Clear sky",9);feed_preview(weather,sizeof(weather),UINT32_MAX-100);
 assert(preview.model.weather.valid&&preview.model.weather.icon==1);
 uint8_t p[12]={SCREEN_MSG_SENSE,2,1};scene_put32(p+4,1);scene_put32(p+8,3);
 feed_preview(p,sizeof(p),UINT32_MAX-50);
 assert(replies==1&&receipt[2]==0&&receipt[3]==3&&scene_u32(receipt+8)==60000);
 assert(preview.model.weather.icon==3&&preview.sense_preview==3);
 /* Actual weather refresh is retained without replacing the preview. */
 weather[1]=0x41;memcpy(weather+92,"Heavy rain",10);feed_preview(weather,sizeof(weather),100);
 assert(preview.model.weather.icon==3&&preview.sense_real_weather.icon==4);
 screen_runtime_tick(&preview,59948);assert(preview.sense_preview==3);
 screen_runtime_tick(&preview,59949);assert(preview.sense_preview==0&&preview.model.weather.icon==4);
 /* Manual stop, invalid mode, and blocked preview do not modify real data. */
 scene_put32(p+4,2);scene_put32(p+8,7);feed_preview(p,sizeof(p),61000);
 assert(preview.sense_preview==7&&!strcmp(preview.model.weather.provider,"sense-test-night"));
 p[2]=2;scene_put32(p+4,3);scene_put32(p+8,0);feed_preview(p,sizeof(p),62000);
 assert(preview.sense_preview==0&&preview.model.weather.icon==4);
 p[2]=1;scene_put32(p+4,4);scene_put32(p+8,8);preview.model.asleep=true;feed_preview(p,sizeof(p),63000);
 assert(receipt[2]==1&&preview.sense_preview==0&&preview.model.weather.icon==4);
 /* Dimmed idle display still renders the home weather; only a dark
  * configured display (or legacy sleep) blocks preview. */
 preview.display.configured=true;preview.display.sleeping=true;preview.display.target=10;
 scene_put32(p+4,5);feed_preview(p,sizeof(p),64000);
 assert(receipt[2]==0&&preview.sense_preview==8);
 p[2]=2;scene_put32(p+4,6);scene_put32(p+8,0);feed_preview(p,sizeof(p),65000);
 assert(preview.sense_preview==0&&preview.model.weather.icon==4);
 preview.display.target=0;p[2]=1;scene_put32(p+4,7);scene_put32(p+8,8);
 feed_preview(p,sizeof(p),66000);
 assert(receipt[2]==1&&preview.sense_preview==0);
 preview.display.target=10;preview.model.page=1;scene_put32(p+4,8);
 feed_preview(p,sizeof(p),67000);
 assert(receipt[2]==1&&preview.sense_preview==0);
}
int main(void){
 check_preview();
 screen_init(&m);assert(!screen_sample_valid(&m,0,0));m.asleep=true;screen_event(&m,1);assert(!m.asleep&&m.page==0);
 for(unsigned i=0;i<m.scene.pages;i++)screen_event(&m,1);assert(m.page==0);screen_event(&m,1);screen_event(&m,2);assert(m.page==0);
 m.home_page_id=m.scene.page[3].id;screen_event(&m,2);assert(m.page==3);
 scene_page swap=m.scene.page[1];m.scene.page[1]=m.scene.page[3];m.scene.page[3]=swap;
 screen_event(&m,2);assert(m.page==1); /* Stable home follows page reordering. */
 m.scene.page[1].enabled=false;m.scene.page[0].enabled=false;
 screen_event(&m,2);assert(m.page==2); /* Disabled/missing home falls to first enabled. */
 m.home_page_id=0;screen_event(&m,2);assert(m.page==2);
 screen_init(&m);
 screen_sample_set(&m,0,23,true,UINT32_MAX-100);assert(screen_sample_valid(&m,0,5));assert(!screen_sample_valid(&m,0,20000));
 screen_sample_set(&m,0,NAN,true,0);assert(!screen_sample_valid(&m,0,0));
 for(unsigned i=0;i<1500;i++){screen_sample_set(&m,2,600,true,i*60000);screen_record(&m,i*60000);screen_record(&m,i*60000);}
 assert(m.count==1440);assert(m.history[m.head].minute==60);
 uint8_t f[]={0x16,5,1,2,0x58,0,0,0x8a};uint16_t value=0;assert(sensor_uart_value(f,8,1,&value)&&value==600);f[7]++;assert(!sensor_uart_value(f,8,1,&value));assert(!sensor_uart_value(f,4,1,&value));
 const uint8_t sht[]={0xbe,0xef,0x92,0xbe,0xef,0x92};float t,h;assert(sensor_sht3x(sht,&t,&h));assert(t>85&&t<86&&h>74&&h<75);
 assert(battery_permille(3000)==0&&battery_permille(4185)==1000&&battery_permille(3662)==500);
 screen_ota ota={0};uint8_t block[1024]={0};assert(!screen_ota_begin(&ota,SCREEN_APP_LIMIT+16));assert(screen_ota_begin(&ota,2048));assert(!screen_ota_accept(&ota,1024,block,1024));assert(screen_ota_accept(&ota,0,block,1024));assert(!screen_ota_verify(&ota,true));assert(!screen_ota_accept(&ota,0,block,1024));assert(screen_ota_accept(&ota,1024,block,1024));assert(!screen_ota_verify(&ota,false));assert(screen_ota_verify(&ota,true));
 assert(!screen_link_encode(NULL,100,1,1,"a",1));
 assert(screen_link_crc32("123456789",9)==0xcbf43926u);
 char wire[1536];unsigned char input[768],decoded[768];for(unsigned i=0;i<768;i++)input[i]=i;
 for(unsigned i=1;i<=768;i++){size_t n=screen_link_encode(wire,sizeof(wire),123,42,input,i);assert(n&&n<1536);uint32_t sid,seq;size_t used=sizeof(decoded);assert(screen_link_decode(wire,n-2,&sid,&seq,decoded,&used));assert(sid==123&&seq==42&&used==i&&!memcmp(input,decoded,i));wire[31]=wire[31]=='0'?'1':'0';used=sizeof(decoded);assert(!screen_link_decode(wire,n-2,&sid,&seq,decoded,&used));}
 size_t one=screen_link_encode(wire,sizeof(wire),1,1,"a",1);size_t capacity=sizeof(decoded);uint32_t sid,seq;
 assert(one==46&&wire[41]=='Q');wire[41]='R';assert(!screen_link_decode(wire,one-2,&sid,&seq,decoded,&capacity));
 screen_link_encode(wire,sizeof(wire),1,1,"abc",3);capacity=2;assert(!screen_link_decode(wire,44,&sid,&seq,decoded,&capacity));
 screen_init(&m);screen_sample_set(&m,MET_CO2,600,true,0);screen_record(&m,0);
 screen_sample_set(&m,MET_CO2,620,true,180000);screen_record(&m,180000);
 assert(m.count==4&&m.history[0].valid&&m.history[1].valid==0&&m.history[2].valid==0&&m.history[3].valid);
 screen_record(&m,180001);assert(m.count==4);
 screen_init(&m);screen_record(&m,UINT32_MAX-5000);screen_record(&m,120000);assert(m.count==3);
 puts("core scenarios passed");
}
