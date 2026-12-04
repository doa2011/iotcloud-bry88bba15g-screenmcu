/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "jpeg_image.h"
#include "album_mode.h"
typedef struct {
  uint32_t id, size, crc, received, at;
  uint16_t width, height;
  uint8_t state;
  uint8_t bytes[MEDIA_JPEG_MAX] __attribute__((aligned(4)));
} media_image;
typedef struct {
  uint32_t id, image, signature, remaining, ttl_remaining;
  uint8_t state, wake, brightness, confirm;
  char title[65], text[513];
  uint8_t source[MEDIA_STREAM_CONFIG_BYTES];
} media_notice;
typedef struct {
  media_image images[MEDIA_IMAGE_SLOTS];
  media_notice queue[MEDIA_QUEUE];
  struct {
    uint32_t id, signature;
    uint8_t state;
  } history[MEDIA_HISTORY];
  unsigned history_next;
  uint32_t active, revision, decoded, decode_errors, pixel_crc, now, last_tick;
  uint32_t last_push_id, source_error;
  uint32_t album_id, decoded_id, previous_pixel_crc;\n  uint8_t transition_effect;\n  uint16_t transition_duration_ms;\n  bool transition_pending;
  album_mode album;
  album_view album_view_state;
  uint16_t width, height;
  bool presented, suspended, parked, source_ready;
  bool tap_pending, tap_page;
  uint32_t tap_at, tap_target;
  uint16_t pixels[MEDIA_WIDTH_MAX * 864u] __attribute__((aligned(64)));\n  /* Retain the last fully presented album image while the next JPEG decodes. */\n  uint16_t previous_pixels[MEDIA_WIDTH_MAX * 864u] __attribute__((aligned(64)));
  media_decode_fn decode;
  void *context;
} screen_media;
extern screen_media media;
void media_init(screen_media *);
/* Give Sense exclusive use of idle RGB storage. JPEG payloads stay pinned;
 * a later album restore must decode again rather than trust stale pixels. */
bool media_sense_cache(screen_media *,bool eligible);
unsigned media_command(screen_media *, const uint8_t *, size_t);
/* actual_visible is set only after the renderer has presented the overlay. */
void media_tick(screen_media *, uint32_t, bool asleep, bool suspended);
const media_notice *media_current(const screen_media *);
bool media_touch(screen_media *);
unsigned media_count(const screen_media *);
unsigned media_view(const screen_media *);
const media_notice *media_at(const screen_media *, unsigned index);
unsigned media_select(screen_media *, unsigned index);
/* Normal pages: 1 after the single-tap window, 2 for double-tap home.
 * Notification confirmation and double-tap stack navigation are consumed. */
unsigned media_button(screen_media *, uint32_t now, bool down, bool released,
                      bool page_tap, bool blocked);
void media_present(screen_media *);
/* Restore the pinned album after a notification used the common RGB arena. */
bool media_album_restore(screen_media *);
unsigned media_album_mode_command(screen_media *, const uint8_t *, size_t,
                                  uint32_t now, uint32_t previous_page_id);
bool media_album_mode_exit(screen_media *, unsigned event);
bool media_album_mode_timeout(screen_media *);
size_t media_album_mode_status(const screen_media *, uint8_t *, size_t);
void media_source_failed(screen_media *, unsigned error);
size_t media_status(const screen_media *, uint8_t *, size_t);
