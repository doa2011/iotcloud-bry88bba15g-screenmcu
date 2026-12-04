/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Independent timeline model: no heap, LVGL, flash or device IO. Coordinates
 * use a normalized 500x280 canvas mapped onto the full physical screen.
 * Positions may extend outside the canvas for natural entry and exit. */
enum sense_kind { SENSE_CLOUD, SENSE_RAIN, SENSE_GLASS, SENSE_RAIN_CLOUD,
 SENSE_WIPER, SENSE_LIGHTNING, SENSE_SNOW, SENSE_ICICLE, SENSE_FROST,
 SENSE_SUN_GLOW, SENSE_STAR, SENSE_MIST, SENSE_WIND };
#define SENSE_MAX_TRACKS 44u
typedef struct {
 uint32_t begin, duration;
 uint16_t seed;
 uint8_t kind, sprite, repeats, cycle;
 int16_t x, y;
} sense_track;
typedef struct {
 uint32_t start;
 uint8_t count;
 sense_track tracks[SENSE_MAX_TRACKS];
} sense_timeline;
typedef struct { int16_t x,y,angle; uint8_t opacity, sprite; uint16_t scale; } sense_pose;
typedef struct { uint16_t height; uint8_t back, shade; } sense_flip_pose;
void sense_start(sense_timeline *,uint8_t htc_code,bool frost,uint32_t now,uint16_t seed,bool wiper);
void sense_start_quality(sense_timeline *,uint8_t htc_code,bool frost,uint32_t now,uint16_t seed,bool wiper,unsigned complexity);
bool sense_sample(const sense_timeline *,unsigned index,uint32_t now,sense_pose *);
sense_flip_pose sense_flip(uint32_t elapsed_ms);

unsigned sense_cloud_zoom(unsigned width,unsigned height,unsigned area_width,bool dark);
typedef struct { uint32_t draw_calls,draw_total_us,draw_max_us,draw_pixels,frames; uint16_t effective_interval_ms,actual_fps_x10; uint8_t complexity,active_particles; } sense_weather_perf_stats;
uint16_t sense_weather_auto_interval(uint16_t current,uint32_t draw_us,uint32_t dirty_pixels,unsigned *stable,unsigned *overload);
void sense_weather_perf_reset(void);
void sense_weather_perf_record(uint32_t draw_us,uint32_t pixels);
void sense_weather_perf_frame(uint32_t now_ms,unsigned active_particles);
void sense_weather_perf_effective(uint16_t interval_ms,unsigned complexity);
void sense_weather_perf_get(sense_weather_perf_stats *);
