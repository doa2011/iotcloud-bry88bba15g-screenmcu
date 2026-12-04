/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sense_animation.h"
#include "screen_caps.h"
#include <string.h>
/* Timings independently transcribed from HTC Home 2.x, pinned in
 * docs/sense-animation.md. Bounded integer sampling for embedded rendering. */
static uint32_t mix(uint32_t x) {
 x^=x>>16; x*=0x7feb352du; x^=x>>15; x*=0x846ca68bu; return x^(x>>16);
}
static unsigned rnd(uint32_t s,unsigned n){return n?mix(s)%n:0;}
static void add(sense_timeline *t,unsigned kind,unsigned count,unsigned seed) {
 for(unsigned i=0;i<count&&t->count<SENSE_MAX_TRACKS;i++){
  sense_track *p=&t->tracks[t->count++];
  p->kind=(uint8_t)kind;p->seed=(uint16_t)mix(seed+kind*65537u+i);
  unsigned s=p->seed;
  switch(kind){
   case SENSE_CLOUD:p->duration=9000+rnd(s,11000);p->repeats=5;break;
   case SENSE_RAIN:p->begin=2500+100*i;p->duration=900+rnd(s,500);p->repeats=25;break;
   case SENSE_GLASS:p->begin=1700+rnd(s,3800)+2000*i;p->duration=6000+rnd(s,1500);p->repeats=2;break;
   case SENSE_RAIN_CLOUD:p->duration=35500;p->repeats=1;p->sprite=(uint8_t)i;break;
   case SENSE_WIPER:p->begin=8000;p->duration=1600;p->repeats=1;break;
   case SENSE_LIGHTNING:p->begin=3000+rnd(s,2500)+1000*(i+1);p->duration=560;p->repeats=3;p->sprite=(uint8_t)i;break;
   case SENSE_SNOW:p->begin=2500+100*i;p->duration=3500+rnd(s,1000);p->repeats=8;break;
   case SENSE_ICICLE:p->begin=1500+rnd(s,1000);p->duration=11500;p->repeats=1;p->sprite=(uint8_t)i;break;
   case SENSE_FROST:p->begin=3000;p->duration=14700;p->repeats=1;break;
   case SENSE_SUN_GLOW:p->duration=6000;p->repeats=3;break;
   case SENSE_STAR:p->begin=100*i;p->duration=2600+rnd(s,2200);p->repeats=5;p->sprite=(uint8_t)i;break;
   case SENSE_MIST:p->duration=8000+rnd(s,4000);p->repeats=3;p->sprite=(uint8_t)i;break;
   case SENSE_WIND:p->begin=180*i;p->duration=2200+rnd(s,1500);p->repeats=7;p->sprite=(uint8_t)i;break;
  }
 }
}
static unsigned density_count(unsigned count,unsigned complexity,unsigned kind){
 static const uint8_t percent[]={100,67,40};
 if(complexity>SCREEN_WEATHER_COMPLEXITY_LIGHT)complexity=SCREEN_WEATHER_COMPLEXITY_BALANCED;
 unsigned pct=complexity==SCREEN_WEATHER_COMPLEXITY_BALANCED&&kind==SENSE_STAR?75u:percent[complexity];
 unsigned n=count*pct/100u;
 return count&&!n?1u:n;
}
static void add_density(sense_timeline *t,unsigned kind,unsigned count,unsigned seed,unsigned complexity){
 add(t,kind,density_count(count,complexity,kind),seed);
}
void sense_start_quality(sense_timeline *t,uint8_t code,bool frost,uint32_t now,uint16_t seed,bool wiper,unsigned complexity){
 memset(t,0,sizeof(*t));t->start=now;
 /* Keep signature scene elements; scale only repeated decorative particles. */
 if(frost){add(t,SENSE_FROST,1,seed);add_density(t,SENSE_ICICLE,3,seed,complexity);}
 switch(code){
 case 1:add(t,SENSE_SUN_GLOW,1,seed);break;
 case 2:add(t,SENSE_SUN_GLOW,1,seed);add_density(t,SENSE_CLOUD,3,seed,complexity);break;
 case 33:add_density(t,SENSE_STAR,7,seed,complexity);break;
 case 35:add_density(t,SENSE_STAR,5,seed,complexity);add_density(t,SENSE_CLOUD,3,seed,complexity);break;
 case 5:case 11:add_density(t,SENSE_MIST,5,seed,complexity);break;
 case 32:add_density(t,SENSE_WIND,6,seed,complexity);break;
 case 3:case 6:case 7:case 8:case 38:add_density(t,SENSE_CLOUD,5,seed,complexity);break;
 case 15:case 16:case 17:add(t,SENSE_LIGHTNING,2,seed); /* fall through */
 case 12:case 13:case 14:case 18:
  add(t,SENSE_RAIN_CLOUD,2,seed);if(wiper)add(t,SENSE_WIPER,1,seed);
  add_density(t,SENSE_GLASS,4,seed,complexity);add_density(t,SENSE_RAIN,30,seed,complexity);break;
 case 19:case 20:case 21:case 22:case 23:case 24:case 25:
  add(t,SENSE_RAIN_CLOUD,2,seed);add_density(t,SENSE_SNOW,30,seed,complexity);break;
 default:break; /* Unknown weather remains static. */
 }
}
void sense_start(sense_timeline *t,uint8_t code,bool frost,uint32_t now,uint16_t seed,bool wiper){
 sense_start_quality(t,code,frost,now,seed,wiper,SCREEN_WEATHER_COMPLEXITY_HIGH);
}
static unsigned fade(unsigned n,unsigned duration){return n>=duration?255u:n*255u/duration;}
bool sense_sample(const sense_timeline *t,unsigned i,uint32_t now,sense_pose *o){
 if(!t||!o||i>=t->count)return false;
 const sense_track *p=&t->tracks[i];uint32_t elapsed=now-t->start;
 if(elapsed<p->begin)return false;
 elapsed-=p->begin;unsigned dur=p->duration,cycle,at;
 if(p->kind==SENSE_LIGHTNING){
  /* Leave the characteristic 3-5.5 s gaps between later flashes. */
  unsigned interval=dur+3000+rnd(p->seed,2500)+1500*(p->sprite+1);
  cycle=elapsed/interval;at=elapsed%interval;
  if(at>=dur)return false;
 }else{cycle=elapsed/dur;at=elapsed%dur;}
 if(cycle>=p->repeats)return false;
 unsigned s=mix(p->seed+cycle*65537u);unsigned q=at*1000u/dur;
 *o=(sense_pose){.opacity=255,.scale=256};
 switch(p->kind){
 case SENSE_CLOUD:
  o->sprite=(uint8_t)(1+rnd(s,9));o->x=(int16_t)(-250+(int)(800*q/1000));o->y=(int16_t)rnd(s+1,115);
  if(at<300)o->opacity=(uint8_t)fade(at,300);
  if(at>dur-1000)o->opacity=(uint8_t)(255-fade(at-(dur-1000),300));
  break;
 case SENSE_RAIN:
  o->x=(int16_t)((int)rnd(s,550)-20-(int)(45*q/1000));
  o->y=(int16_t)(-20+(int)(320*q/1000));o->opacity=179;break;
 case SENSE_GLASS:
  o->sprite=(uint8_t)(1+rnd(s,7));o->x=(int16_t)rnd(s+1,500);
  {unsigned y=rnd(s+2,180);o->y=(int16_t)(y+(300-y)*q/1000);}
  o->opacity=(uint8_t)fade(at,300);break;
 case SENSE_RAIN_CLOUD:
  o->sprite=p->sprite?6:8;o->y=p->sprite?35:10;
  if(at<3500)o->x=(int16_t)(p->sprite?500-(int)(270*at/3500):-240+(int)(270*at/3500));
  else if(at<32000)o->x=(int16_t)(p->sprite?230-(int)(90*(at-3500)/28500):30+(int)(90*(at-3500)/28500));
  else o->x=(int16_t)(p->sprite?140-(int)(400*(at-32000)/3500):120+(int)(400*(at-32000)/3500));
  o->opacity=(uint8_t)(242*fade(at,300)/255);
  if(at>=34500)o->opacity=(uint8_t)(242*(255-fade(at-34500,1000))/255);
  break;
 case SENSE_WIPER:
  o->angle=(int16_t)(at<800?170-(int)(340*at/800):-170+(int)(340*(at-800)/800));break;
 case SENSE_LIGHTNING:{
  static const uint8_t alpha[]={0,179,128,255,179,204,179,128,0};
  unsigned k=at/70,r=at%70;
  o->opacity=(uint8_t)((alpha[k]*(70-r)+alpha[k+1]*r)/70);
  o->sprite=(uint8_t)(1+rnd(s,3));o->x=p->sprite?270:120;o->y=p->sprite?85:55;break;}
 case SENSE_SNOW:
  o->sprite=(uint8_t)(1+rnd(s,5));o->scale=(uint16_t)(91+rnd(s+1,275));
  o->x=(int16_t)((int)rnd(s+2,500)+(int)rnd(s+3,81)-40);
  /* Small bounded wind sway; deterministic in elapsed time. */
  o->x+=(int16_t)((int)(q<500?q:1000-q)*(int)(rnd(s+4,31))/500-15);
  o->y=(int16_t)(-12+(int)(310*q/1000));
  if(q>=940)o->opacity=(uint8_t)(255-fade(at-dur*94/100,dur*6/100));
  break;
 case SENSE_ICICLE:
  o->sprite=(uint8_t)(3-p->sprite);o->x=(int16_t)(102+139*p->sprite);o->y=30;
  o->scale=(uint16_t)(256*fade(at,2700)/255);
  if(at>dur-500)o->opacity=(uint8_t)(255-fade(at-(dur-500),500));
  break;
 case SENSE_SUN_GLOW:
  o->angle=(int16_t)(at*45u/dur);o->opacity=(uint8_t)(65+((q<500?q:1000-q)*110)/500);break;
 case SENSE_STAR:
  o->sprite=p->sprite;o->x=(int16_t)(80+rnd(s,340));o->y=(int16_t)(15+rnd(s+1,125));
  o->opacity=(uint8_t)((q<500?q:1000-q)*230/500);break;
 case SENSE_MIST:
  o->x=(int16_t)(-220+(int)(770*q/1000));o->y=(int16_t)(20+p->sprite*51);
  o->opacity=(uint8_t)((q<500?q:1000-q)*90/500);break;
 case SENSE_WIND:
  o->x=(int16_t)(-90+(int)(590*q/1000));o->y=(int16_t)(50+p->sprite*25);
  o->opacity=(uint8_t)((q<500?q:1000-q)*180/500);break;
 case SENSE_FROST:
  o->opacity=(uint8_t)(102*fade(at,1500)/255);
  if(at>=14000)o->opacity=(uint8_t)(102*(255-fade(at-14000,700))/255);
  break;
 }
 return true;
}
sense_flip_pose sense_flip(uint32_t elapsed){
 /* Fixed-point approximation of the original 180 degree fold: accelerating
  * first 80%, decelerating last 20%, with a projected half-page height.
  * Output height is normalized 0..1000; no floating point or trigonometry. */
 if(elapsed>=500)return (sense_flip_pose){1000,1,0};
 unsigned t=elapsed*2,angle;
 if(t<800)angle=t*t/800;else{unsigned r=1000-t;angle=1000-r*r/200;}
 /* angle maps 0..1000 to 0..180 degrees. Use a parabolic cosine approx. */
 unsigned dist=angle<500?500-angle:angle-500;
 unsigned h=dist*(1500-dist)/500;
 return (sense_flip_pose){(uint16_t)h,(uint8_t)(angle>=500),(uint8_t)((1000-h)*140/1000)};
}

/* Resource pack uses tiny textures to bound NOR and decoded cache use.
 * Scale at draw time, not at load time; max 8x, preserve aspect ratio. */
unsigned sense_cloud_zoom(unsigned width,unsigned height,unsigned area_width,bool dark){
 unsigned side=width>height?width:height;if(!side)return 256;
 unsigned target=area_width*(dark?45u:32u)/100u;
 unsigned z=target*256u/side;
 return z<256?256:z>2048?2048:z;
}


/* Invalidation batching preserves all particles, textures and alpha precision. */
static sense_weather_perf_stats weather_perf;
static uint32_t weather_last_frame_ms;
uint16_t sense_weather_auto_interval(uint16_t current,uint32_t draw_us,uint32_t dirty_pixels,unsigned *stable,unsigned *overload){
 static const uint16_t steps[]={33,40,50,66,80,100};unsigned at=2;
 for(unsigned i=0;i<sizeof(steps)/sizeof(steps[0]);i++)if(steps[i]>=current){at=i;break;}
 bool heavy=draw_us>(uint32_t)current*700u||dirty_pixels>=480u*854u*70u/100u;
 bool light=draw_us<(uint32_t)current*200u&&dirty_pixels<480u*854u/3u;
 if(heavy){if(stable)*stable=0;if(overload&&++*overload>=2u){if(at+1<sizeof(steps)/sizeof(steps[0]))at++;*overload=0;}}
 else if(light){if(overload)*overload=0;if(stable&&++*stable>=8u){if(at)at--;*stable=0;}}
 else{if(stable)*stable=0;if(overload)*overload=0;}
 return steps[at];
}
void sense_weather_perf_reset(void){memset(&weather_perf,0,sizeof(weather_perf));weather_last_frame_ms=0;}
void sense_weather_perf_record(uint32_t draw_us,uint32_t pixels){++weather_perf.draw_calls;weather_perf.draw_total_us+=draw_us;if(draw_us>weather_perf.draw_max_us)weather_perf.draw_max_us=draw_us;weather_perf.draw_pixels+=pixels;}
void sense_weather_perf_frame(uint32_t now_ms,unsigned active_particles){
 if(weather_last_frame_ms){uint32_t dt=now_ms-weather_last_frame_ms;if(dt&&dt<=1000u){uint32_t fps=10000u/dt;if(fps>65535u)fps=65535u;weather_perf.actual_fps_x10=weather_perf.actual_fps_x10?(uint16_t)((3u*weather_perf.actual_fps_x10+fps)/4u):(uint16_t)fps;}else if(dt>1000u)weather_perf.actual_fps_x10=0;}
 weather_last_frame_ms=now_ms;++weather_perf.frames;weather_perf.active_particles=(uint8_t)(active_particles>255u?255u:active_particles);
}
void sense_weather_perf_effective(uint16_t interval_ms,unsigned complexity){weather_perf.effective_interval_ms=interval_ms;weather_perf.complexity=(uint8_t)complexity;}
void sense_weather_perf_get(sense_weather_perf_stats *out){if(out)*out=weather_perf;}
