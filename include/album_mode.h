/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* A dedicated media view, not an index into the editable scene array. */
enum { ALBUM_EXIT_SINGLE=1, ALBUM_EXIT_DOUBLE=2, ALBUM_EXIT_MANUAL_PAGE=4 };
enum {
  ALBUM_TRANSITION_NONE=0, ALBUM_TRANSITION_CROSSFADE=1,
  ALBUM_TRANSITION_SLIDE_LEFT=2, ALBUM_TRANSITION_SLIDE_UP=3,
  ALBUM_TRANSITION_WIPE_LEFT=4, ALBUM_TRANSITION_WIPE_DOWN=5,
  ALBUM_TRANSITION_BLINDS=6, ALBUM_TRANSITION_CHECKERBOARD=7,
  ALBUM_TRANSITION_CENTER_OUT=8, ALBUM_TRANSITION_EDGE_IN=9,
  ALBUM_TRANSITION_ZOOM_FADE=10, ALBUM_TRANSITION_RANDOM=11,
  ALBUM_TRANSITION_COUNT=10
};
typedef enum {
  ALBUM_INACTIVE, ALBUM_VISIBLE, ALBUM_IDLE_OFF,
  ALBUM_SCHEDULE_OFF, ALBUM_OTA_BLOCKED
} album_view;
typedef struct {
  bool above_schedule;
  uint8_t brightness, exit_mask;
  uint16_t external_minutes, battery_minutes;
  uint8_t transition;
  uint16_t transition_ms;
} album_policy;
typedef struct {
  album_policy policy;
  uint32_t session, previous_page_id, wake_at;
  bool active, idle_expired, wake_grace;
  bool battery_mode_known, battery_mode;
  bool tap_pending;
  uint32_t tap_at, random_state;
  uint8_t last_transition;
} album_mode;
void album_policy_default(album_policy *);
bool album_policy_valid(const album_policy *);
void album_mode_init(album_mode *);
bool album_mode_configure(album_mode *, const album_policy *);
bool album_mode_start(album_mode *, uint32_t session, uint32_t previous_page_id, uint32_t now);
bool album_mode_stop(album_mode *, uint32_t session);
void album_mode_wake(album_mode *, uint32_t now);
bool album_mode_exit(album_mode *, unsigned event);
/* End a battery/external idle-expired session without user gesture policy. */
bool album_mode_timeout(album_mode *);
unsigned album_mode_button(album_mode *, uint32_t now, bool down, bool released,
                           bool wake_only, bool blocked);
album_view album_mode_step(album_mode *, uint32_t now, bool battery,
                           bool scheduled_off, bool ota);
unsigned album_mode_brightness(const album_mode *, album_view, unsigned ceiling);\nuint8_t album_mode_choose_transition(album_mode *, uint32_t seed);
