#include "sense_animation.h"
#include "screen_caps.h"
#include <assert.h>
#include <stdio.h>
static unsigned count(const sense_timeline *t,unsigned kind){
 unsigned n=0;for(unsigned i=0;i<t->count;i++)n+=t->tracks[i].kind==kind;return n;
}
int main(void){
 sense_timeline t;sense_pose p;
 assert(sense_cloud_zoom(20,10,320,false)==1305);
 assert(sense_cloud_zoom(20,10,320,true)==1843);
 assert(sense_cloud_zoom(1,1,320,true)==2048);
 sense_start(&t,3,false,100,5,true);
 assert(t.count==5&&count(&t,SENSE_CLOUD)==5);
 assert(sense_sample(&t,0,100,&p)&&p.opacity==0&&p.x==-250);
 assert(sense_sample(&t,0,100+t.tracks[0].duration-1,&p)&&p.x>=500);
 assert(!sense_sample(&t,0,100+t.tracks[0].duration*5,&p));
 sense_start(&t,12,false,UINT32_MAX-100,8,true);
 assert(count(&t,SENSE_RAIN)==30&&count(&t,SENSE_GLASS)==4&&count(&t,SENSE_WIPER)==1);
 unsigned rain=0;while(t.tracks[rain].kind!=SENSE_RAIN)rain++;
 assert(sense_sample(&t,rain,t.start+t.tracks[rain].begin,&p)&&p.y<0);
 assert(sense_sample(&t,rain,t.start+t.tracks[rain].begin+t.tracks[rain].duration-1,&p)&&p.y>280);
 unsigned w=0;while(t.tracks[w].kind!=SENSE_WIPER)w++;
 assert(!sense_sample(&t,w,t.start+7999,&p));
 assert(sense_sample(&t,w,t.start+8000,&p)&&p.angle==170);
 assert(sense_sample(&t,w,t.start+8800,&p)&&p.angle==-170);
 assert(!sense_sample(&t,w,t.start+9600,&p));
 sense_start(&t,16,true,0,42,true);
 assert(t.count<=SENSE_MAX_TRACKS&&count(&t,SENSE_LIGHTNING)==2&&count(&t,SENSE_FROST)==1&&count(&t,SENSE_RAIN)==30);
 unsigned l=0;while(t.tracks[l].kind!=SENSE_LIGHTNING)l++;
 unsigned begin=t.tracks[l].begin;
 assert(sense_sample(&t,l,begin+210,&p)&&p.opacity==255);
 assert(!sense_sample(&t,l,begin+560,&p));
 sense_start(&t,22,false,0,42,false);assert(count(&t,SENSE_SNOW)==30);
 sense_start_quality(&t,12,false,0,42,true,SCREEN_WEATHER_COMPLEXITY_HIGH);assert(count(&t,SENSE_RAIN)==30&&count(&t,SENSE_GLASS)==4);
 sense_start_quality(&t,12,false,0,42,true,SCREEN_WEATHER_COMPLEXITY_BALANCED);assert(count(&t,SENSE_RAIN)==21&&count(&t,SENSE_GLASS)==3);
 sense_start_quality(&t,12,false,0,42,true,SCREEN_WEATHER_COMPLEXITY_LIGHT);assert(count(&t,SENSE_RAIN)==12&&count(&t,SENSE_GLASS)==2);
 sense_start_quality(&t,22,false,0,42,false,SCREEN_WEATHER_COMPLEXITY_LIGHT);assert(count(&t,SENSE_SNOW)==12&&count(&t,SENSE_RAIN_CLOUD)==2);
 sense_start(&t,11,false,0,42,false);assert(count(&t,SENSE_MIST)==5);
 sense_start(&t,1,false,0,42,true);assert(count(&t,SENSE_SUN_GLOW)==1);
 assert(sense_sample(&t,0,1500,&p)&&p.angle>0&&p.opacity>65);
 sense_start(&t,33,false,0,42,true);assert(count(&t,SENSE_STAR)==7);
 sense_start(&t,2,false,0,42,true);assert(count(&t,SENSE_SUN_GLOW)==1&&count(&t,SENSE_CLOUD)==3);
 sense_start(&t,32,false,0,42,true);assert(count(&t,SENSE_WIND)==6);
 sense_flip_pose a=sense_flip(0),b=sense_flip(500);
 assert(a.height==1000&&!a.back&&b.height==1000&&b.back);
 unsigned min=1001;for(unsigned i=0;i<=500;i++){sense_flip_pose f=sense_flip(i);assert(f.height<=1000);if(f.height<min)min=f.height;}
 assert(min<10);
 unsigned stable=0,overload=0;uint16_t interval=50;
 interval=sense_weather_auto_interval(interval,40000,480u*854u,&stable,&overload);assert(interval==50);
 interval=sense_weather_auto_interval(interval,40000,480u*854u,&stable,&overload);assert(interval==66);
 stable=overload=0;interval=66;for(unsigned i=0;i<8;i++)interval=sense_weather_auto_interval(interval,1000,10000,&stable,&overload);assert(interval==50);
 sense_weather_perf_reset();sense_weather_perf_record(123,456);sense_weather_perf_record(77,200);sense_weather_perf_effective(66,SCREEN_WEATHER_COMPLEXITY_BALANCED);
 sense_weather_perf_stats stats;sense_weather_perf_get(&stats);
 assert(stats.draw_calls==2&&stats.draw_total_us==200&&stats.draw_max_us==123&&stats.draw_pixels==656&&stats.effective_interval_ms==66);
 sense_weather_perf_reset();sense_weather_perf_frame(1000,18);sense_weather_perf_frame(1100,16);sense_weather_perf_frame(1150,12);
 sense_weather_perf_get(&stats);assert(stats.frames==3&&stats.actual_fps_x10==125&&stats.active_particles==12);
 puts("Sense timing: weather adaptive interval and render telemetry");
}
