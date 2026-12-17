# Screen MCU OTA 2.0 — live maintenance owner (2026-11-30)

## Purpose

The ordinary G3 MCU update now prefers the existing healthy application
session. The ESP32 sends `+screen_recover:1` without first resetting a normal
MCU into the early recovery window. This avoids exposing the old recovery-start
path to operations that require initialized SDRAM.

## MCU-side changes

- The `+screen_recover:1` handler calls `maintenance_query()` first and sets
  `guard.held` only if the maintenance UART owner accepts the request.
- A rejected/duplicate entry reports `screen_ota_error maintenance_busy` rather
  than silently leaving a recovery hold behind.
- `maintenance_query()` refuses a second owner while a transfer is active or a
  verified image is still staged.
- An explicit ESP32 cancel (`+download_bin:ERROR<0070>`) is accepted even after
  raw transfer state has ended but the image remains staged. It aborts the
  staged image and releases the maintenance activity hold.
- The existing `normal_ready` guard around `sense_install_cancel()` remains
  mandatory: recovery mode must never access SDRAM-backed Sense state before
  normal initialization.

## Safety boundaries retained

- Raw OTA bytes remain isolated from text/business parsing.
- Offset, chunk-size, image-size and MD5 checks remain enforced.
- NOR erase/write/readback failures and timeouts release the UART owner.
- Staging does not activate the image. Activation remains a separate Guard
  operation with supported-loader validation, full NOR rehash and A1 commit.
- The post-commit reset/handoff path is unchanged.

## Host tests

`tests/maintenance.c` now verifies:

- A duplicate query is rejected while the raw transfer owner is active.
- A staged image cannot be overwritten by a second query.
- Explicit cancellation releases the staged reservation and media hold.
- A subsequent update can start after cancellation.
- Existing full-image transfer, slow NOR, corruption, timeout and cleanup tests
  continue to run.

CI validation does not replace the real-device acceptance sequence. The
ESP32-side OTA 2.0 notes define the normal-live and recovery-mode board tests.
