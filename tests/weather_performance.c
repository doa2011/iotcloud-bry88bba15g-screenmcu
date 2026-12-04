#include "runtime.h"
#include "sense_animation.h"
#include <assert.h>
#include <string.h>
static char tx[256];static size_t txlen;static uint32_t request_sequence;
static bool send_wire(void *ctx,const char *p,size_t n){(void)ctx;if(n>sizeof(tx))return false;memcpy(tx,p,n);txlen=n;return true;}
static void send_request(screen_runtime *s,uint8_t op,uint8_t mode,uint8_t complexity,uint16_t interval,uint32_t id){
 uint8_t p[SCREEN_WEATHER_PERFORMANCE_REQUEST_BYTES]={SCREEN_MSG_WEATHER_PERFORMANCE,1,op,mode,complexity,(uint8_t)interval,(uint8_t)(interval>>8),0};
 scene_put32(p+8,id);char wire[128];size_t n=screen_link_encode(wire,sizeof(wire),s->caps.session,++request_sequence,p,sizeof(p));assert(n);txlen=0;screen_runtime_feed(s,wire,n,100);
}
static void decode_reply(uint8_t *reply,size_t *n,uint32_t *session,uint32_t *seq){assert(txlen>=2);assert(screen_link_decode(tx,txlen-2,session,seq,reply,n));}
int main(void){
 screen_runtime s;screen_runtime_init(&s);s.caps.ready=true;s.caps.session=0x12345678;s.caps.capabilities=SCREEN_CAP_WEATHER_PERFORMANCE;s.send=send_wire;
 send_request(&s,SCREEN_WEATHER_PERFORMANCE_SET,SCREEN_WEATHER_PERFORMANCE_MANUAL,SCREEN_WEATHER_COMPLEXITY_LIGHT,66,0x10203040);
 uint8_t reply[64];size_t n=sizeof(reply);uint32_t session,seq;decode_reply(reply,&n,&session,&seq);
 assert(session==s.caps.session&&seq==1&&n==SCREEN_WEATHER_PERFORMANCE_STATUS_BYTES&&reply[0]==SCREEN_MSG_WEATHER_PERFORMANCE_STATUS&&reply[2]==0);
 assert(scene_u32(reply+12)==0x10203040&&reply[3]==SCREEN_WEATHER_PERFORMANCE_MANUAL&&reply[4]==SCREEN_WEATHER_COMPLEXITY_LIGHT);
 assert((reply[5]|reply[6]<<8)==66&&s.model.weather_performance.interval_ms==66);
 assert(reply[32]==0&&reply[33]==0&&reply[34]==0&&scene_u32(reply+36)==0);
 send_request(&s,SCREEN_WEATHER_PERFORMANCE_GET,0,0,0,0x10203041);n=sizeof(reply);decode_reply(reply,&n,&session,&seq);
 assert(n==SCREEN_WEATHER_PERFORMANCE_STATUS_BYTES&&reply[2]==0&&scene_u32(reply+12)==0x10203041&&reply[3]==SCREEN_WEATHER_PERFORMANCE_MANUAL);
 uint8_t invalid[SCREEN_WEATHER_PERFORMANCE_REQUEST_BYTES]={SCREEN_MSG_WEATHER_PERFORMANCE,1,SCREEN_WEATHER_PERFORMANCE_SET,SCREEN_WEATHER_PERFORMANCE_MANUAL,SCREEN_WEATHER_COMPLEXITY_HIGH,20,0,0};
 scene_put32(invalid+8,9);char wire[128];n=screen_link_encode(wire,sizeof(wire),s.caps.session,++request_sequence,invalid,sizeof(invalid));txlen=0;screen_runtime_feed(&s,wire,n,200);
 assert(!txlen&&s.model.weather_performance.interval_ms==66);return 0;
}