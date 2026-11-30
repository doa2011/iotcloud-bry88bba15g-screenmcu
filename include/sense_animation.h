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
bool sense_sample(const sense_timeline *,unsigned index,uint32_t now,sense_pose *);
sense_flip_pose sense_flip(uint32_t elapsed_ms);

unsigned sense_cloud_zoom(unsigned width,unsigned height,unsigned area_width,bool dark);
