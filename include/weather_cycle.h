#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef struct {uint32_t since; unsigned play,quiet; bool resting;} weather_cycle;
/* Clear play on departure. Start each phase at the actual transition. */
static inline bool weather_running(weather_cycle *c,uint32_t now,unsigned play,unsigned quiet){
 if(!play)play=15;
 if(c->play!=play||c->quiet!=quiet)
   *c=(weather_cycle){now,play,quiet,false};
 if(quiet && (uint32_t)(now-c->since)>=(c->resting?quiet*60000u:play*1000u)){
   c->resting=!c->resting;
   c->since=now;
 }
 return !c->resting;
}
