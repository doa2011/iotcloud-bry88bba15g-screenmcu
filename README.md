# iotcloud · 大金第三代屏幕 MCU

BRY88BBA15G 的独立 SWM34SVET6-50 应用，480 × 854 RGB565，LVGL 8.3.11。
配套 ESP32 固件与免拆迁移教程见 [iotcloud](https://phicomm-io.github.io/guides/daikin-g3-guide.html)。

- 保留原厂 UART 业务和串口 OTA；社区扩展采用能力协商。本版使用 SCN3、APP1 和第四版维护诊断，配套 RC6 ESP32；无扩展声明时使用原厂协议。
- 九种组件：时钟、数值、文字、折线、柱状、饼图、天气、提醒、摄像头图片。支持最多八页、32 组件、原始值／等级、256 点本地曲线、主题、独立配色、壁纸与语言设置。
- 外部文字／JPEG 通知采用圆角卡片堆叠，最多 16 条消息及 4 张图片。支持黑屏临时唤醒、显示后定时关闭或单击确认；双击前触摸键按 0（原页面）→1→2→3→4→0 切换。
- MCU 主动请求 HTTP(S) MJPEG、解析 Basic／Digest、multipart／chunked，并通过 JPEG 硬件解码；ESP32 持续读取上游并将旧待传 JPEG 替换为最新完整帧，保留正在传输帧。默认 UART 115200，恢复阶段可协商 230400、460800、921600 或自动选择。接口与图片格式见[媒体协议](https://phicomm-io.github.io/iotcloud-community-protocols/zh/daikin-g3-media/)。
- 触摸翻页、ESP32 控制换页、真实 PWM 亮度、休眠与每周计划、RTC、传感器、补偿、校准及电池状态。
- 上电先运行 SRAM 维护服务；ESP32 默认短时间后放行业务，可关闭自动放行。继承 WDT 的处理与传感器启停保留；OTA 时降亮度并关闭 AM1008L，结束后恢复。
- 完整中文字库、壁纸位于可选外部 NOR；限时校验后缓存到 SDRAM，资源错误降级为内置字体与纯色背景，继续提供通信及升级。
- 应用位于 `0x14000`，长度 421888 字节。安装检查应用、NOR 暂存、回读及复制尾区；不要求引导备份或引导 MD5 白名单，不修改原厂引导区。

[屏幕交互演示](https://phicomm-io.github.io/dakin_lvgl/) · [WebUI 演示](https://phicomm-io.github.io/demos/daikin-g3/) · [设计要求](docs/UI-REDESIGN-PLAN.md) · [串口恢复与 WDT](docs/RECOVERY-WDT.md) · [电源管理](docs/POWER-MANAGEMENT.md)

## 本分支增强：Sense HD 与独立媒体模式

基于 [phicomm-io/iotcloud-bry88bba15g-screenmcu](https://github.com/phicomm-io/iotcloud-bry88bba15g-screenmcu)，保持原厂 UART 业务、应用地址、原厂引导兼容及第三方许可。以下为相对本次开发的上游基线（`a84036d`）的主要扩展；上游后续更新可能包含类似功能。

| 方向 | 本分支主要改动 |
| --- | --- |
| HTC Sense 风格首页 | 独立时、分、秒整组数字翻页，仅变化的时间单元翻动。小时/分钟原生 195×150，秒 58×45 并叠放于分钟右下角；顶部日期与状态栏、底部三列本地传感器。保持预设首页几何布局，支持更换三列传感器绑定。 |
| 全屏动态天气 | 天气层位于时钟上方，云、雨、雷雨、雪等可跨越组件边界；高分辨率资源、粒子缩放、透明混合及局部脏区优化，避免不必要的整屏重绘。 |
| Sense HD 资源 | 保留 IOTSNS01 格式、120 个稳定资源 ID；使用约 1 MiB NOR 银行、无损 RLE、显式资源替换、CRC 和回读校验；失效回退内置资源，不依赖外部资源完成启动。资源安装无需重启 MCU。 |
| 共享内存与绘制 | Sense HD 时钟、天气资源与媒体复用共享内存区，按所有权互斥；相册和天气不同时占用资源，撤销租约前停止相关绘制/资源读取。优化 JPEG/RGB565 渲染路径和帧更新。 |
| 独立全屏相册 | 独立于普通场景页与通知栈的全屏媒体模式；会话/帧所有权约束防止退出后被旧帧重新拉起，保留上一张直到新图准备完成。支持独立亮度、供电状态超时、手势退出与恢复原页面。 |
| OTA 与恢复 | 完善维护 UART 独占、重复请求/暂存镜像保护、取消及 NOR 回读校验、启动会话与镜像摘要验证，避免相册/天气与升级同时占用资源；保留原厂引导区。 |

**配套与验收（2026-12-02）：** 屏幕 MCU [fe513a5](https://github.com/doa2011/iotcloud-bry88bba15g-screenmcu/commit/fe513a5c765b515e05b8dfb576c9b4651281f22e) 与 ESP32 [99391ab](https://github.com/doa2011/iotcloud-community-firmware/commit/99391ab70829b100f9ccd5dbf508b92608bd6a2f)、WebUI [f6a1762](https://github.com/doa2011/iotcloud-community-frontend/commit/f6a1762058d17730d9f4023b1e33d8223f9616f5) 为本次用户实机验收组合。MCU [验收构建 CI](https://github.com/doa2011/iotcloud-bry88bba15g-screenmcu/actions/runs/46654995050) · [主线合并 PR #20](https://github.com/doa2011/iotcloud-bry88bba15g-screenmcu/pull/20)。这不代表所有热升级异常路径均已修复。

详细说明：[Sense HD](docs/SENSE-HD-20261201.md) · [相册策略](docs/album-mode-design.md) · [媒体绘制](docs/MEDIA-PERFORMANCE.md) · [OTA 维护模式](docs/OTA-2.0-LIVE-MAINTENANCE-20261130.md)。历史设计文档中的候选状态以当时记录为准。

Sense HD 资源采用用户本地转换：[在线工具](https://doa2011.github.io/g3-ota/sense-builder/) 或 `tools/prepare_sense_assets.py --device-hd --confirm-local-use`。不公开再分发 HTC 专有天气源素材或转换包；替换单银行资源时旧包不能保证保留，失败使用内置资源。

**安装：** 只使用匹配的 `screen_firmware.bin` 应用镜像（421888 字节，地址 `0x14000`），不要当成整片 Flash 镜像；首次迁移、恢复镜像与普通社区 MCU 升级路径应区分。热升级卡住及失败恢复仍需专项验证。

## 构建

依赖来源、版本和摘要见 `dependencies.lock.json`、`cjson.lock.json`、`platform/swm34s/sdk.lock.json`。SDK 使用芯片厂商原始 SWM341_Lib；代码与资源分别遵循 `LICENSE` 和 `resources`／字体目录中的第三方许可。

```sh
cmake -S . -B ~/.cache/phicomm/screen-host -DCMAKE_BUILD_TYPE=Release
cmake --build ~/.cache/phicomm/screen-host -j8
ctest --test-dir ~/.cache/phicomm/screen-host --output-on-failure

cmake -S . -B ~/.cache/phicomm/screen-arm \
  -DCMAKE_TOOLCHAIN_FILE=platform/swm34s/arm-none-eabi.cmake \
  -DSCREEN_BUILD_FIRMWARE=ON -DSCREEN_BUILD_PREVIEW=OFF \
  -DSWM_SDK_DIR=/absolute/path/to/SWM341_Lib
cmake --build ~/.cache/phicomm/screen-arm -j8
```

最小维护镜像可另建目录并加 `-DSCREEN_RECOVERY_ONLY=ON`。产物包含应用 `.bin`、ELF、map、Git 版本、清单和 SHA256SUMS；应用镜像不能作为整片 Flash 使用。
预览可通过 `python3 -m http.server --directory simulator/ui-preview 8080` 打开。

## English

Independent SWM34SVET6-50 application for the Daikin BRY88BBA15G, using LVGL 8.3.11 at 480 × 854. It retains stock UART business traffic and UART OTA, adds negotiated SCN3 layouts, APP1 appearance and v4 maintenance diagnostics, and pairs with the RC6 ESP32 firmware. Stock ESP32 operation uses the original UART protocol.

Nine widget types cover clocks, measurements, text, line/bar/pie charts, weather, reminders and camera images. Themes, wallpaper, language, touch/remote paging, brightness and weekly sleep plans are configurable through the shared WebUI. Fonts and wallpaper are optional NOR resources, checked and cached in SDRAM; failed resources fall back without blocking sensors, communication or OTA.

External text/JPEG notifications use rounded stacked cards, with 16 messages and four image slots. They can temporarily wake a dark screen and disappear after their visible duration or a confirming tap. Double tap the front touch key to cycle 0 (normal page), 1, 2, 3, 4, then 0. The MCU requests HTTP(S) MJPEG, handles Basic/Digest and multipart/chunked responses, and decodes JPEG in hardware; ESP32 continuously drains the source and replaces older pending JPEGs with the latest complete frame while preserving the transmitting frame. UART defaults to 115200 and negotiates 230400, 460800, 921600 or automatic selection during recovery. See the [media protocol](https://phicomm-io.github.io/iotcloud-community-protocols/en/daikin-g3-media/) for API and image requirements.

The application starts with an SRAM maintenance service. The ESP32 normally resumes business after a short delay; automatic resume can be disabled. Updates preserve the factory bootloader and verify the staged application and reserved copy tail. Boot backups are optional; no boot MD5 allowlist gates activation. The padded application is 421888 bytes at `0x14000`, not a full-flash image. Build commands above produce Git identity, ELF, map, manifest and checksums. The SDK and dependencies are hash pinned. See the [English device guide](https://phicomm-io.github.io/guides/en/daikin-g3-guide.html).

## OTA 安装提示 / Installation note

新脚本与配套 ESP32 可将完整 MCU 应用直接发送给原厂 MCU，无需先安装恢复镜像；原厂版本和引导摘要不作为白名单。建议首次操作前保存已有备份并保持稳定供电。串口 OTA 仍依赖原厂引导的复制协议；未知引导的兼容性需自行核对，应用不会改写它。

The paired ESP32 and tool can send the complete MCU application directly to stock firmware, without a recovery-first step or stock-version/boot-digest allowlist. Keep an existing backup and stable power when possible. UART OTA still relies on the existing factory loader copy contract; check compatibility for other loaders. The application does not rewrite the boot region.

串口 OTA 暖重启安装仍有已知故障：部分已验证暂存的安装会停在原厂升级画面，尚未定位根因。当前交接调整不代表该问题已修复。

Warm-reset UART OTA installation has an unresolved failure: some verified staged installs remain on the factory upgrade screen. The handoff changes do not establish a fix.

### URL notifications

`screen.push.send` can carry a transient HTTP(S) JPEG/MJPEG `url` with the same
resolution, frame limit and authentication options as a page camera. A repeated
queued URL renews the existing notice; `last_push_id` reports the canonical ID.
The first frame starts the visible countdown, with a 15-second visible loading
limit. A single source owner retains the saved page configuration and restores it
after the notification releases the network/JPEG/RGB arena. Notification frames
invalidate only their image rectangle; they do not rebuild the page or stack.
Capability bit 25 gates URL push, and status version 3 adds source ownership and
remaining duration. Queue depth stays 16 and uploaded image cache stays 4.

通知 `id` 由外部调用端指定。新增 `screen.push.update` 可局部修改文字、图片、
HTTP(S) 图片或 MJPEG 图源、显示方式和亮屏选项，并延长剩余时长；隐藏通知
保持原队列位置，结束后的 ID 不会重播。通知层独立复用 LVGL 对象，标题/正文
更新只绘制相应区域，续时和隐藏内容更新不产生像素刷新；遮挡的业务页返回时
更新至最新数据。详见 [媒体 API](https://phicomm-io.github.io/iotcloud-community-protocols/daikin-g3-media/)。

External clients assign stable notification IDs. `screen.push.update` patches supplied
fields, including text, uploaded images, HTTP(S) images/MJPEG, dismissal and wake
options. Duration patches extend remaining visible time. Updates preserve queue
position and view selection; completed IDs never replay. The independent LVGL
notification layer retains objects, redraws changed title/body regions only, and
performs no pixel work for duration or hidden-content updates. Covered business
content catches up when the normal page returns.

通知支持独立的 `ttl_ms`（接收后过期，0 关闭，上限一天），排队、隐藏、等待确认和维护暂停时继续计时；`duration_ms` 仍仅计算实际显示时长。`overflow` 可选择默认 `reject`、`drop_newest`、`drop_oldest`，后者淘汰最早等待消息并保护当前显示项。状态区分 `expired`、`dropped`、`evicted`。局部更新可重设或关闭过期时间。能力位 27 和状态版本 4 表示过期与队列策略支持。

Notifications accept an independent `ttl_ms` from receipt (0 disables; maximum one day), including time queued, hidden, awaiting confirmation or suspended for maintenance. `duration_ms` still counts visible presentation only. Per-message `overflow` chooses `reject` (default), `drop_newest`, or `drop_oldest` (oldest waiting item, preserving the current notice). Terminal states distinguish `expired`, `dropped`, and `evicted`. A partial update can reset or disable expiry. Capability bit 27 and status version 4 identify this support.
