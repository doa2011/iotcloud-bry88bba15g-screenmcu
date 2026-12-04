# Dedicated G3 album mode — implementation contract (phase 1)

Baseline: be2491d1 (the verified screen OTA baseline pinned by ESP32 212f52c5).
The existing six scene pages, page IDs, binary scene layout, backups, bootloader,
maintenance and OTA recovery remain unchanged. The proposed seventh page is a
separate media view owned by the MCU, not an index into the editable scene array.
This avoids changing SCN3 and existing page-control protocol semantics.

## Policy and lifecycle

- MCU owns the session, independent backlight and inactivity state. ESP32 stores
  and synchronizes versioned policy, with readback; expose a dedicated Album
  settings section in WebUI (local MCU settings UI may follow if feasible).
- Explicit HA start wakes the screen immediately, even if scheduled asleep.
  High priority ignores ordinary sleep/page changes, but not OTA or safety
  limits. Low priority provides a 30-second wake grace, then respects scheduled
  screen-off; the normal global idle timeout is replaced by the album timeout.
- Separate external/battery minutes, zero = always on; defaults 0/5, brightness
  30% bounded by global ceiling. Photo arrival never resets timeout.
- Screen-off only changes visibility; it never ends a session. Schedule end
  resumes the album if its independent timer has not expired. A user wake
  resets the independent timer; an explicit session start is idempotent.
- Default exit: double-click or explicit manual ordinary-page switch; single
  click wakes without exit. Make each exit trigger configurable; HA stop
  always available. Preserve prior enabled page by stable ID, fallback home.
- A stopped session cannot be revived by a retry or a new image. Session/epoch
  fences must be checked end-to-end. HA must not keep forcing page six or seven
  on each photo; retain the last successfully presented frame until replacement.
- OTA retains exclusive ownership and current tested recovery behavior. No
  concurrent JPEG, NOR, reset or page command during maintenance. Any active
  album is suspended or terminated through the established OTA epoch barrier.
- Phase 1 contains a host-testable policy core only. It intentionally does not
  change hardware rendering, active wire protocol, MCU application or HA.
  No functional album-mode firmware is ready for hardware validation yet.

## Subsequent integration

1. MCU: connect policy core to the media owner, render a dedicated full-screen
   view, route physical gestures and explicit page actions, and report session,
   reason and actual backlight. Keep ordinary scene page index valid.
2. ESP32: version/capability negotiate album mode, policy set/get/start/stop/wake,
   persist settings and include them in existing full config backup/restore.
   Synchronize against MCU ACK/readback, preserve OTA ownership.
3. Frontend: dedicated Album mode settings with high/low priority, brightness,
   power-source timeouts, exit choices and restore-page behavior.
4. HA: replace page-six assumptions for capable MCU; preserve legacy fallback;
   switch reflects active session, not backlight; manual exit does not
   immediately re-enter. Stop uploader on session/epoch mismatch.
5. Test both power modes, start while asleep, schedule boundaries, idle-off
   retaining mode, wake, gesture configuration, explicit stop, duplicate/stale
   commands, failed next frame, six ordinary pages, backup/restore, OTA regressions.

## Confirmed defaults

User confirmed high priority, external always on, battery five minutes, 30% brightness, single-click exit disabled, double-click and manual-page exit enabled. HA stop remains unconditional.
The media owner now has session-fenced policy/start/stop/wake/frame handlers; application and wire dispatch integration follows. No hardware behavior change is claimed for this intermediate commit.

## MCU application integration candidate

New wire commands 17–21 (policy/start/stop/wake/frame) are session fenced.
The 20-byte album status tail is requested by a six-byte PING (last byte 1);
legacy five-byte PINGs retain original length. Status header version 6 advertises
support. Ordinary page index stays valid. Explicit page changes exit only if
configured; double-click goes home and single-click (if enabled) goes next.
Dedicated album backlight policy is evaluated independently in the board loop.
The first frame is optional on start; a placeholder appears until it arrives.
ESP32 API, persistence, WebUI and HA integration are not yet implemented.


## Album photo transitions

The dedicated album policy also controls a transition engine. The wire policy is
backward compatible with the original eight-byte policy payload; protocol v7
adds a transition ID and duration (100–1500 ms), and extends only the opt-in
album status tail. Legacy 20-byte status readers remain unchanged.

Transition IDs are stable: 0 none, 1 crossfade, 2 slide-left, 3 slide-up,
4 horizontal wipe, 5 vertical wipe, 6 blinds, 7 checkerboard, 8 center-out,
9 edge-in, 10 zoom-fade, and 11 mixed-random. Mixed-random chooses among the
ten effects and avoids repeating the immediately previous effect.

The MCU retains the previous decoded RGB565 photo while decoding the next one.
The transition renderer uses clipped LVGL image objects over those two frames;
it never decodes or scales a photo during the animation. The normal photo is
kept visible until the next JPEG has decoded successfully. A failed decode
restores the previous image and does not start a transition. The UI controls
and settings are persisted by the ESP32 and restored to protocol-v7 MCUs.


## Runtime UART baud renegotiation for the album
The media link now accepts MEDIA_BAUD after normal startup when the current binary link is healthy, while continuing to reject changes during maintenance, an existing baud phase, or a lost link. The MCU still performs the existing BAUD_READY → timed switch → probe echo → BAUD_CONFIRM handshake. This is required when entering dedicated album mode from an already-running 115200 link; ESP32-only retry logic cannot change the MCU UART divider.
