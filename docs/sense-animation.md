# HTC Home 2.x reference port
Pinned reference: https://github.com/artemshuba/htchome/tree/9f8c265cf2ee01626ab0a2139488a81b8052d26f/v2/Widgets/WeatherClockWidget

The Apache-2.0 repository license is recorded at https://github.com/artemshuba/htchome/blob/9f8c265cf2ee01626ab0a2139488a81b8052d26f/LICENSE.md. Rights to individual HTC-like third-party graphics have not been independently established. No upstream PNGs are copied into this repository or CI artifacts. The converter consumes a locally supplied checkout; do not redistribute its output without appropriate rights.

## Round 1
- Fixed pool of 40 tracks; deterministic elapsed-time sampling, including finite cloud, rain, glass, snow, rain cloud, wiper, lightning, frost and icicle sequences.
- Original reference code categories and durations; bounded approximations for stochastic movement. Severe storm plus frost can exceed pool capacity (rain count reduced).
- Integer projected half-page timing is an approximation, not the full LVGL compositor.
- All 120 source PNG paths and Git blob identities are pinned. Local converter verifies source bytes, preserves alpha and emits RGB565LE+A8, plus manifest.
- No NOR address allocation, rendering integration or ESP32 protocol change in this round. Existing album firmware remains untouched.
- Next: renderer, actual local asset size measurements, independent clock half-page rendering, richer provider code mapping, preview captures and board timing.

Reference files: WeatherClock.xaml.cs, FlipClockControl.xaml, WeatherAnimation/{Cloud,RainCloud,Raindrop,Raindrop2,RainWiper,Snowflake,Lightning,Icicle}.xaml and corresponding C# files.

Local conversion (requires Pillow):
```sh
git clone https://github.com/artemshuba/htchome
git -C htchome checkout 9f8c265cf2ee01626ab0a2139488a81b8052d26f
python tools/prepare_sense_assets.py htchome out/sense --confirm-local-use
```
No produced files are a flashable resource bank.

## Round 2 — retained clock renderer
Three retained RGB565 raster tiles, independently updated on each changed digit pair, with fixed SDRAM digit masks and projected half-page sampling. A hinge and dynamic shading separate the faces. 500 ms reference timing; integer approximation of perspective, not WPF 3D. Sleep, OTA, page changes and album entry finish in-flight flips. Host regression captures real LVGL framebuffers at intermediate phases for review. Original PNG skin and weather rendering remain pending.

## Round 2a — target memory budget
The host renderer passed, but target linking failed because SDRAM usage reached 7,502,552 bytes, violating the existing 896 KiB headroom assertion by 31,448 bytes. Pack digit coverage to two bits (lossless for the current 1/2-bpp fonts) and use separately sized seconds storage. Static tile data drops from 118,272 to 61,760 bytes (56,512 bytes saved), excluding small metadata. Keep the linker headroom assertion and all rendering tests intact; actual target usage requires CI confirmation.

## Round 3 — weather layer
One transparent LVGL overlay clipped to the default clock/weather area, with a 50 ms timer and 44 fixed tracks (enough for storm plus frost). Finite effects, sensor rows and rail excluded. Stop on sleep/page change, OTA, album, notification, stale weather. No decoded PNG cache or NOR allocation. This is procedural fallback artwork, not a pixel-identical HTC resource renderer; rain-wiper streak masking and precise source sprite blending remain pending. Tests capture rain, wiper and finished frames and compare local sensor pixels. Hardware frame rate is not yet measured.

## Round 4 — immutable sprite pack
The local converter now emits IOTSNS01, a sorted stable ID directory plus interleaved RGB565LE/A8 pixels. The C mount validates dimensions, bounds, exact lengths and per-image CRC; no copy or allocation. The caller owns resident immutable memory. LVGL draws static weather icons and particle sprites directly when mounted; fallback remains. Original PNGs are not distributed. CI uses synthetic sprites and malformed-pack tests. Physical NOR allocation, asynchronous reading, bounded resident cache, wiper rotation/streak masking and ESP upload are deliberately not implemented yet. This is not a board-installable resource package.

## Round 5 — bounded device read path
The last MiB [0xf00000,0x1000000) is outside the documented managed font banks (ending at 0xf00000), wallpaper banks and factory OTA interval. Factory ownership of the last MiB is **not proven**. This round adds a read-only magic probe and strictly bounded reader; no erase, write, upload, or bank ownership change. An absent/corrupt pack is ignored. Do not program the candidate bank before full NOR backup and ownership review. A 12 KiB fixed sprite arena plus directory (<16 KiB total) fits the prior target's remaining budget; target CI is required. Metadata and individual sprite reads are limited to 256 bytes per poll. Draw calls queue misses, never perform I/O. CRC verifies before publication; cache retains sprites until weather/page changes and gracefully falls back on capacity misses. The experimental --device-small conversion profile caps icons at 48 px and other sprites at 24 px; full fidelity, larger compressed assets, storage authorization and upload remain future work. Loading is gated by OTA, font/wallpaper/media ownership and home visibility. Tests cover read bounds, asynchronous misses, CRC rejection and cache reset.

## Round 6 — compressed assets and wiper
Optional per-sprite lossless RGB565+A8 RLE (four-byte run records, raw fallback when compression is not beneficial). CRC is over decoded pixels, expansion bounded by declared dimensions and cache capacity. Compressed packs require the asynchronous reader; raw memory mount remains unchanged. Cache increases to 16 KiB, with the same linker headroom assertion. Wiper uses source texture when resident, top-center pivot and original 170 to -170 degree 800 ms stroke; streak mask is a 12-strip approximation of the original moving gradient with finite fade. No additional alpha framebuffer. Synthetic tests only; actual PNG fidelity, compression ratios, real timing, NOR ownership and resource upload are still unverified.

## Round 7 — physical homepage visual revision
User's physical photo confirmed first-page clocks and sensors after cold boot but the visual result was unsatisfactory. Default five-item homepage now uses dedicated physical sizing without modifying SCN3 or other pages: 218 px clock, 250 px weather and three 90 px sensor rows. Clock tiles are 125% scaled using existing image data, with deeper split shading and hinge edges. Larger weather artwork and a provisional night icon use local clock 19:00–06:00, not astronomical/provider day-night data. Original resources still need deployment; this is not a pixel-perfect HTC skin. No new persistent pixel buffers; CI and physical performance remain required.

## Physical layout feedback — equal clock and weather replay
All three digit pairs use the same 104x80 retained tile, clock72 font and 344/256 scale. Total static tile pixels/masks 62,400 bytes (640 bytes more than earlier). Date above clock; centered 220 px weather icon with outdoor city/temperature and conditions; CO2, temperature and PM2.5 share a bottom row with thin dividers. Default logical scene IDs are unchanged; other pages retain the grid. Weather animation now runs for sunny, partly cloudy, night, fog/haze and wind as well as original rain/snow/thunder, with finite sequences repeated after a 2 s pause while visible. Clear/night/fog/wind effects are new procedural additions, not extracted HTC animations. Source sprites still optional and not deployed. Tests check bottom alignment, actual framebuffer changes for rain replay and clear/night, sensor pixels unchanged. Day/night still uses local time heuristic; real board frame rate not verified.

## First-install deployment gate
The dedicated sense resource channel (0x39/0x3a, optional capability) scans the entire last MiB for erased bytes before writing. It never erases existing data, including an interrupted transfer; occupied storage is refused. Sequential chunks are read back and whole CRC checked before publishing header magic. Existing font/wallpaper/OTA banks are untouched. A malformed package is not rendered by the existing loader. This is a first-install-only candidate; actual NOR ownership and power-loss recovery require physical review. A valid local pack and ESP32 command bridge are required; no assets are bundled.
