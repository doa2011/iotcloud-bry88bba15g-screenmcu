#include "weather_cycle.h"
#include <assert.h>
int main(void){
 weather_cycle c={0};
 assert(weather_running(&c,UINT32_MAX-999,2,1));
 assert(weather_running(&c,999,2,1));
 assert(!weather_running(&c,1000,2,1));
 assert(!weather_running(&c,60999,2,1));
 assert(weather_running(&c,61000,2,1));
 assert(!weather_running(&c,63000,2,1));
 c.play=0;
 assert(weather_running(&c,63001,2,1));
 assert(weather_running(&c,65001,2,0));
 assert(weather_running(&c,999999,2,0));
}
