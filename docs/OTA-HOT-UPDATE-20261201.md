# G3 MCU hot-update board test

Base: Sense HD release 70b4b19. The first test image is built from 9f38be0.
This note gives the second image a distinct Git-derived identity with identical OTA logic.

The stock SV.04.00.04.00 application (SHA-256 1d0b848af6195b39849260a3c9ff2a020d574ca9b98c2c2665d2278f349796c2) writes A1 at 0x7f0000. Its OTA completion calls the reset wrapper at 0x17d98 from 0x2dbb2 or 0x2dbc8. The wrapper resets GPIOA and TIMR (mask 0x801) then calls the AIRCR reset routine at 0x20190. The reviewed stock bootloader SHA-256 is ccb9d414186c5ea47823badf5083f7ab5b1b61b02c6a8d0510af6ee31bebdf09. The input binaries are in the ESP repository under docs/public/assets/firmware/stock. The vendor source is the pinned Synwit SWM341 SDK dated 2025-08-07.

After the full staged digest, copy-tail check and synchronous A1 readback, the old application can no longer abandon installation on another NOR status query. The final UART reply has a finite polling budget independent of SysTick. A lost first bin_summary gets one retry after two seconds while the MCU is waiting for metadata. The existing deadline remains in force.

For the board test, keep the same ESP32 version, use stable power and the screen firmware upload page. Install image A, confirm its running version, then hot-update from A to image B. The old source firmware controls the first handoff. Record the source session, start and finish times, and target digest. For the second hop require a new MCU session, normal mode, matching running image MD5 and resumed sensor updates without external reset. On failure capture screen.update.get, screen.recovery.get and status.get before taking recovery action. A metadata timeout occurs before image transfer. A verified stage still awaits activation and boot confirmation.

Host tests cover full transfer, corruption, tail/flag readback, ACK loss and metadata retry. tools/check_committed_handoff.py tests the linked ARM callbacks with frozen SysTick, UART writable or permanently full, and panel initialized or inactive. It stops at the MCU reset request. Physical NOR copying and post-reset service recovery require the board test.
