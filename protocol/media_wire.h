/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define MEDIA_CHUNK 512u
#define MEDIA_PACKET_MAX 1152u
#define MEDIA_STREAM_CONFIG_BYTES 519u
#define MEDIA_SOURCE_TIMEOUT_MS 15000u
#define MEDIA_JPEG_MAX (128u * 1024u)
#define MEDIA_WIDTH_MAX 480u
#define MEDIA_HEIGHT_MAX 854u
#define MEDIA_QUEUE 16u
#define MEDIA_IMAGE_SLOTS 4u
#define MEDIA_STACK 4u
#define MEDIA_HISTORY 16u
#define MEDIA_STATUS_IMAGES 44u
#define MEDIA_STATUS_QUEUE (MEDIA_STATUS_IMAGES + MEDIA_IMAGE_SLOTS * 17u)
#define MEDIA_STATUS_QUEUE_ITEM_BYTES 14u
#define MEDIA_TTL_MAX_MS 86400000u
#define MEDIA_STATUS_HISTORY (MEDIA_STATUS_QUEUE + MEDIA_QUEUE * MEDIA_STATUS_QUEUE_ITEM_BYTES)
#define MEDIA_STATUS_BYTES (MEDIA_STATUS_HISTORY + MEDIA_HISTORY * 5u)
#define MEDIA_STREAM_STATUS_BYTES 48u
#define MEDIA_DECODER_DETAIL_BYTES 64u
#define MEDIA_ALBUM_MODE_STATUS_BYTES_V6 20u
#define MEDIA_ALBUM_MODE_STATUS_BYTES 23u
#define MEDIA_TAP_WINDOW_MS 350u
/* Zero-delimited, escaped binary records are consumed before either text
 * parser. Header: GM, version, channel, boot session LE32, sequence LE32,
 * payload length LE16; CRC32 covers header and payload. No Flash writes. */
enum {
  MEDIA_LINK = 0,
  MEDIA_COMMAND = 1,
  MEDIA_REPLY = 2,
  MEDIA_SOCKET = 3,
  MEDIA_SOCKET_ACK = 4,
  MEDIA_SOCKET_EVENT = 5
};
enum {
  MEDIA_PING = 1,
  MEDIA_PONG,
  MEDIA_BAUD,
  MEDIA_BAUD_READY,
  MEDIA_BAUD_PROBE,
  MEDIA_BAUD_CONFIRM
};
enum {
  MEDIA_BEGIN = 1,
  MEDIA_WRITE,
  MEDIA_COMMIT,
  MEDIA_CANCEL,
  MEDIA_PUSH,
  MEDIA_DISMISS,
  MEDIA_QUERY,
  MEDIA_STREAM_CONFIG,
  MEDIA_STREAM_START,
  MEDIA_STREAM_STOP,
  MEDIA_SELECT,
  MEDIA_PUSH_URL,
  MEDIA_PUSH_UPDATE,
  MEDIA_PUSH_POLICY,
  MEDIA_ALBUM_SET,
  MEDIA_ALBUM_CLEAR,
  MEDIA_ALBUM_MODE_POLICY,
  MEDIA_ALBUM_MODE_START,
  MEDIA_ALBUM_MODE_STOP,
  MEDIA_ALBUM_MODE_WAKE,
  MEDIA_ALBUM_MODE_FRAME
};
/* Presence mask for MEDIA_PUSH_UPDATE. Source bytes follow the mask only
 * when at least one MEDIA_UPDATE_SOURCE bit is set. */
#define MEDIA_UPDATE_TITLE (1u << 0)
#define MEDIA_UPDATE_TEXT (1u << 1)
#define MEDIA_UPDATE_IMAGE (1u << 2)
#define MEDIA_UPDATE_MODE (1u << 3)
#define MEDIA_UPDATE_DURATION (1u << 4)
#define MEDIA_UPDATE_WAKE (1u << 5)
#define MEDIA_UPDATE_BRIGHTNESS (1u << 6)
#define MEDIA_UPDATE_URL (1u << 7)
#define MEDIA_UPDATE_USERNAME (1u << 8)
#define MEDIA_UPDATE_PASSWORD (1u << 9)
#define MEDIA_UPDATE_WIDTH (1u << 10)
#define MEDIA_UPDATE_HEIGHT (1u << 11)
#define MEDIA_UPDATE_FPS (1u << 12)
#define MEDIA_UPDATE_TLS (1u << 13)
#define MEDIA_UPDATE_TTL (1u << 14)
#define MEDIA_UPDATE_ALL ((1u << 15) - 1u)
#define MEDIA_UPDATE_SOURCE (((1u << 14) - 1u) & ~127u)
enum { MEDIA_OVERFLOW_REJECT, MEDIA_OVERFLOW_DROP_NEWEST, MEDIA_OVERFLOW_DROP_OLDEST };
enum {
  MEDIA_OK = 0,
  MEDIA_RANGE,
  MEDIA_BUSY,
  MEDIA_NOT_FOUND,
  MEDIA_CRC,
  MEDIA_FORMAT,
  MEDIA_DECODE,
  MEDIA_OFFLINE
};
enum {
  PUSH_EMPTY = 0,
  PUSH_QUEUED,
  PUSH_DISPLAYED,
  PUSH_CONFIRMED,
  PUSH_TIMEDOUT,
  PUSH_DISMISSED,
  PUSH_FAILED,
  PUSH_EXPIRED,
  PUSH_DROPPED,
  PUSH_EVICTED
};
enum {
  MEDIA_NET_OPEN = 1,
  MEDIA_NET_WRITE,
  MEDIA_NET_CLOSE,
  MEDIA_NET_CONNECTED,
  MEDIA_NET_CLOSED,
  MEDIA_NET_ERROR
};
typedef void (*media_packet_fn)(void *, unsigned, uint32_t, uint32_t,
                                const uint8_t *, size_t);
typedef struct {
  uint8_t bytes[MEDIA_PACKET_MAX + 18];
  uint16_t used;
  bool active, escape, discard, resync;
  uint32_t at, crc_errors, framing_errors;
  void *context;
  media_packet_fn packet;
} media_parser;
uint32_t media_crc32(const void *, size_t);
uint32_t media_u32(const uint8_t *);
void media_put32(uint8_t *, uint32_t);
/* Returns true for every binary byte, including corrupt/oversize frames. */
bool media_feed(media_parser *, unsigned, uint32_t);
/* Known UART loss: discard partial bytes until a delimiter starts a clean record. */
void media_resync(media_parser *, uint32_t);
/* Release binary RX ownership without resetting dispatch or error counters. */
void media_reset(media_parser *);
size_t media_encode(uint8_t *, size_t, unsigned, uint32_t, uint32_t,
                    const void *, size_t);
bool media_rate_valid(uint32_t);
