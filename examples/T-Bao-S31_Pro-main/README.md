# T-Bao S31

AI pet firmware for the **T-Bao S31 / ESP32-S31**. The project combines Xiaozhi voice chat, a round touch UI, camera vision, media playback, and motion control in one ESP-IDF application.

> Current status: the T-Bao S31 board configuration, camera/audio/display drivers, and application features are integrated. The code can be used to build the firmware.

[中文说明](README_cn.md)

## Features

- **Xiaozhi voice chat**: the offline wake word `你好小智`, WebSocket cloud ASR, LLM, and TTS, plus emote states and live captions.
- **Touch UI**: LVGL 9 and `esp_emote_expression` with home, launcher, dialogue, camera, music, video, game, timer, motion, settings, and about pages.
- **Camera and vision**: an OV2640/OV3660-compatible PARLIO JPEG camera with on-screen preview, HTTP MJPEG `/stream`, JPEG `/snapshot`, recording, lightweight face detection/face following, and Pomodoro guard mode.
- **Music and video**: local audio/video playback from microSD; online music search resolves playable URLs from multiple public APIs and passes them to the player.
- **Motion control**: dual motors and a servo with touch, Web, voice, and MCP control sources, speed limits, motion sequences, and failsafe handling.
- **Connectivity and control**: Wi-Fi provisioning, volume/brightness settings, device settings, MCP tools, and an HTTP preview service.
- **Buddy Together v3**: the game card uses ESP-NOW to connect to a Pet Ring. It supports relative-zero calibration on Start, two-way verification and partner recovery, and full-range motion control with Start/Stop. The cream-colored rounded two-pet stage features an original, eye-bearing Baozai and a visiting Buddy, with six interactions and 16 sets of local mystery dialogue. No separate app was added; this revision has not been compiled or flashed.

## Pet Ring integration

Ring firmware: [Lilygo Pet Ring example](https://github.com/liurbinbin/T-QT-C6/tree/main/examples/Lilygo_Pet_Ring).

On the robot, open **Game → Buddy Together**; on the ring, open **Care → Play → Link**. The devices discover each other automatically the first time. After checking the six-digit code, confirm once on each side. **Pressing Start uses the currently worn pose as the relative zero**, so the ring does not need to return to a previous level position or wait for a one-second calibration. If one input sample is abnormal, the ring first sends a zero target and resumes the same drive within a short recovery window. Authorization is still revoked after 180 ms without a reliable pose, on control timeout, fault, STOP, or exit. After a real disconnect, automatic reconnection does not start the robot; a new Start is required.

Straight-ahead priority, direction modes and extra dead zones, differential-drive limits, and the 35%/25% scaling have been removed as requested. Forward/backward and left/right inputs independently use the full ±1.0 range, and PWM can reach ±100% rather than being fixed at full power. Only linked reverse/turn control smoothly compensates the minimum start value from 18% to 40%; other control sources are unchanged. Zero input still stops the robot. The low-level driver no longer clears working PWM on every update, fixing the 80 ms direction-change delay after returning to zero. **Force and maximum speed are substantially higher; test with the wheels off the ground first.** STOP, disconnect, input, low-battery, fault, and authorization protections remain in place. Pins and the saved wheel-direction settings are not changed.

Baozai's square face, yellow side ring, and wheel-leg shape are product-inspired; Buddy's appearance is read only from the ring. The pairing entrance, wave, run-together, hug, whisper, high-five, and pat interactions all have on-screen animations. Run-together does not drive the wheels, and an interaction stops an active drive first. Only waving may produce a small physical nod when arbitration permits it. No cloud service, TTS, or new audio assets are involved.

See [`components/petlink/README.md`](components/petlink/README.md) for the complete protocol, synchronization details, and hardware checklist. `python -I tests/test_petlink_contract.py` is a source-level contract test and does not compile the firmware. The ring also has reference state simulations and font/copy checks; these do not prove wireless stability or SDK compilation. The C++ core and image-sentinel tests have been updated but were not compiled or run in this revision. For user testing, raise the wheels first. The system has no fall protection, obstacle avoidance, or precision-positioning capability.

## GlassLink glasses gesture control

Glasses firmware: [T-Glass AstraPort example](https://github.com/Xinyuan-LilyGO/T-Glass-V3/tree/master/examples/AstraPort).

**Game → Glasses Gestures** is a separate sub-game from **Buddy Together**. It pairs with T-Glass AstraPort over ESP-NOW and displays pixel animations of Baozai and black, double-rimmed glasses. Gesture 1 moves forward, 2 moves backward, 3 turns left, 4 turns right, and 5 performs one timed spin. After both ends verify the code, tap **Allow gesture control** on the robot; short-press TOUCH on the glasses to start. Pressing the STOP button at the bottom stops the robot immediately and locks gesture control.

## Hardware and board configuration

The supported board name is `tbao_s31_board`; its definition is in [`boards/tbao_s31_board`](boards/tbao_s31_board).

| Module | Configuration |
| --- | --- |
| MCU | ESP32-S31, target `esp32s31`, 16 MB Flash + PSRAM |
| LCD | ST7796S, approximately 1.54 inch, 320×320, 8-bit PARLIO/I80; bus GPIO36/37/38/39/40/42/43/44 |
| Touch | FT6336/FT6336U at I2C address `0x38`; reset and interrupt are provided by XL9555 |
| Audio | ES8389 playback + ES7210 dual-microphone capture; I2S GPIO6/7/8/9/10 |
| Camera | OV2640/OV3660, PARLIO JPEG; SCCB GPIO3/4, RESET GPIO45, XCLK GPIO55, data GPIO46..53, PCLK GPIO54, HREF GPIO57 |
| Storage | microSD over 4-bit SDMMC: D0..D3 = GPIO20..23, CLK = GPIO24, CMD = GPIO25, mounted at `/sdcard` |
| Expansion/actuators | XL9555 GPIO expander, dual motor driver, servo output, and LCD backlight PWM |

See [`pinmap_cn.md`](pinmap_cn.md) for the complete pin, power, and connector mapping.

## Requirements

- ESP-IDF **6.1 or newer**, configured for target `esp32s31`.
- Python, CMake, Ninja, and the `riscv32-esp-elf` toolchain supplied by ESP-IDF.
- On Windows, run the commands below in an ESP-IDF PowerShell environment. On Linux/macOS, replace the PowerShell-specific steps with the equivalent shell commands.

Check the environment:

```bash
idf.py --version
idf.py --list-targets | findstr esp32s31
```

## Build and flash

Run these commands from the repository root:

```bash
# Select the target on a fresh checkout
idf.py set-target esp32s31

# Optional: re-resolve or fetch dependencies
idf.py reconfigure

# Build
idf.py build

# Flash (append `-p COM12` when a specific port is needed)
idf.py flash
```

### First-time provisioning and model setup

After flashing, Xiaozhi AI is disabled by default and the device can enter its offline UI without provisioning Wi-Fi. When network access is needed, open **设置 → WLAN → 重新配置 WiFi** and follow the on-screen instructions. Then open [xiaozhi.me](https://xiaozhi.me/), go to the console, choose **Add device** in the upper-right corner, and enter the six-digit code shown on the display or in the serial log to configure the cloud model.

### Voice control behavior

After boot, say **你好小智** once. The device responds, but this first response only enters the wake state and does not start a conversation. Say **你好小智** a second time; the device may not respond again, but you can then say something such as “Tell me a joke” to start the conversation. If the device later stops responding, say **你好小智** again to wake it.

### Motion calibration

Open **移动** and tap **校准** in the upper-right corner. Other motion sources are paused during calibration. Canceling or leaving the page restores the previous configuration; tapping Save persists it in NVS across restarts and applies it to touch, Web, Xiaozhi, and face-follow control.

- **Wheel direction**: reverse motor A/B independently or swap A/B. The **修正当前错向** preset addresses left moving forward, right moving backward, backward turning right, and forward turning left. Raise the wheels, hold forward/back/left/right to verify the result, then save. Each wheel test is limited to 1.5 seconds; releasing the button or pressing STOP stops it immediately.
- **Servo limits**: selecting the low/high endpoint, dragging the slider, or using ±10 μs fine adjustment smoothly previews the current physical pulse. PWM is released within at most 3 seconds after the last adjustment; **停止试位** ends the preview immediately. **按住试位** also stops on release. Endpoints can be previewed independently; Save checks that both are within 1100–1900 μs and at least 100 μs apart. The high endpoint may have a smaller pulse width than the low endpoint for reversed installations. Do not hold the servo against a mechanical limit; releasing PWM removes holding torque.

### Face-follow tuning

Face-follow behavior depends on static friction, vehicle weight, and the surface material. If tracking is unstable, adjust the default value at line 26 of [`main/face_follow_controller.c`](main/face_follow_controller.c):

```c
#define FACE_FOLLOW_DEFAULT_YAW_DRIVE 0.14f
```

Make small changes around `0.14f`; keep the default or consult an AI assistant when unsure about the parameter.

After changing files under `boards/tbao_s31_board`, run:

```bash
idf.py gen-bmgr-config -b tbao_s31_board -c ./boards
idf.py reconfigure
idf.py build
```

## Memory diagnostics

The current player accepts MJPEG only. Idle H.264 software-decoder registration and H.264 IRAM placement are disabled; MP4/AVI files still need to be converted to MJPEG as described below. The 4 KiB text-response buffer used for photo recognition is explicitly allocated in PSRAM.

Filter the serial output for `APP_MEMORY` to view memory diagnostics:

- `boot` / `boot_ready`: before and after application initialization. At `boot_ready`, the main-task stack has not yet been reclaimed, so steady-state free memory may increase later.
- `runtime_before` / `runtime_after`: before and after AI enable/disable or language-restart lifecycle handling.
- Page name: heap state after a page transition completes.
- `periodic`: one report every 10 seconds by default, using the existing lifecycle worker without taking the UI lock. AI startup/shutdown can delay a sample; `window_ms` shows the actual interval. Missed reports do not accumulate.

Illustrative output (heap sizes and stack headroom in bytes):

```text
APP_MEMORY: periodic uptime_s=120 window_ms=10000 tasks=34 cpu0=59% cpu1=37% chip_c=49 chip_peak_c=50 cpu_mhz=320 cpu_min_mhz=320 cpu_max_mhz=320 freq_samples=40
APP_MEMORY: periodic lvgl_active=1 lvgl_age_ms=9 lvgl_gap_max_ms=310 touch_count=3 touch_max_ms=23 touch_missed=0 gestures=3 dispatch_max_ms=133
APP_MEMORY: periodic page=launcher ui_age_ms=18 ui_gap_max_ms=310 lock_timeouts=0 lvgl_reads=820 lcd_flushes=36 lcd_max_ms=23 lcd_pending_ms=0 UI_SLOW
APP_MEMORY: periodic internal: free=32768 min=16000 largest=12288 B alloc_blocks=446 free_blocks=60
APP_MEMORY: periodic internal_dma: free=24576 min=12000 largest=8192 B alloc_blocks=421 free_blocks=45
APP_MEMORY: periodic psram: free=10500000 min=8500000 largest=6200000 B alloc_blocks=920 free_blocks=85
APP_MEMORY: periodic task=xiaozhi_runtime stack=internal stack_free_min=2536 B
```

Keep the serial output for 30 seconds before and after a stall. Compare samples on the same page with the same features enabled:

- `internal` is internal SRAM. `internal_dma` is a subset, not additional capacity. Falling `free` with growing `alloc_blocks` or `tasks` can indicate retained resources. Falling `largest` and rising `free_blocks` despite recovered `free` suggest fragmentation. `min` aggregates each heap’s historical low-water mark; it is not a simultaneous minimum and does not recover. Sampling can miss transient peaks.
- `cpu0/1` estimate per-core utilization from idle-task deltas. `chip_c` measures die temperature in °C, not battery temperature. Unavailable readings use `-1`. The sensor driver is installed once when periodic diagnostics are enabled.
- CPU clock tree and die temperature are sampled about every 250 ms. `cpu_mhz` is the latest reading, `cpu_min_mhz` / `cpu_max_mhz` are valid extrema for this window, `freq_samples` counts valid frequency readings (~40 per 10 seconds), and `chip_peak_c` is the highest sampled temperature. Unavailable values use `-1`. Short dips can be missed; a lower reading alone does not prove thermal throttling.
- `lvgl_active=0` indicates an intentional pause, excluded from polling gaps. `lvgl_age_ms` measures time since the last LVGL input poll or resume, `lvgl_gap_max_ms` the longest completed interval. `touch_count` / `touch_max_ms` count and time presses from controller detection to the first LVGL read, not display completion. `touch_missed` counts releases without an observed LVGL press.
- `gestures` / `dispatch_max_ms` count gesture dispatches and measure the longest wait from the last contact sample to the start of dispatch, including 4 consecutive empty samples (~40 ms) and queueing. This also works in face mode. A zero count means no latency samples. Poll, press or dispatch delays of 250 ms or more also flag `UI_SLOW`.
- If `ui_gap_max_ms` exceeds 150 ms, `touch_max_ms` 100 ms, `dispatch_max_ms` 250 ms, an LCD flush 100 ms, or the measured `cpu_mhz` falls below the configured frequency, one `APP_MEMORY: EVENT=...` line is emitted with SRAM, DMA, PSRAM, frequency and chip temperature at the event. Each event type is latched until recovery to avoid log flooding. An `ADC configuration lost` battery warning also emits `EVENT=battery_adc_configuration_lost`.

- `page` is the last page to complete a tick. `ui_age_ms` is time since a successful page tick, `ui_gap_max_ms` the longest completed tick interval in this window (normally ~50 ms, not FPS). `lock_timeouts` counts tick failures to acquire the LVGL lock. `lvgl_reads` counts LVGL input polls, not touches; face and direct video modes intentionally pause LVGL.
- `lcd_flushes` counts completed flush calls, not frames. `lcd_max_ms` measures the longest completed flush and `lcd_pending_ms` the current unfinished one, excluding TX lock acquisition. Static pages may have no flushes. A tick or LCD delay of 250 ms or more, or a tick lock timeout, adds `UI_SLOW` as a search hint, not a diagnosis.
- `lvgl_frames` counts one frame at the last region's DMA completion. `lvgl_fps` averages over the whole window, including idle time, and excludes emote and direct video. `frame_max_ms` measures the longest LVGL render-start to final DMA completion. `frame_over_33ms` counts frames taking more than 33 ms, not dropped frames.

**Display regression check**: T-Bao S31 uses software rotation and full-frame double buffering. Each redraw composites the background and transparent layers before one DMA transfer. Look for `T-Bao S31 LCD: software rotation, sync full` at startup. Rapidly drag the desktop back and forth and release, open and close Control Center, adjust sliders, then return from the face and direct video. Check previous icon positions, edges and text for stale pixels. DMA completion is not panel scan synchronization; the current board pinout does not list a usable TE signal.

Each task samples its own stack. The system is not paused, and handles for other tasks that may become invalid are not retained. Current coverage includes main-task startup completion, the page-navigation task, the lifecycle worker, battery sampling, touch dispatch, and—when accessed—motion Web status responses and camera snapshot/stream. It does not include every system task, WebSocket task, or battery-protection task. The periodic limit applies at each instrumented task's sampling points; it does not guarantee a log from every task every 10 seconds. `stack_free_min` is the minimum remaining stack since that task was created, already reported in bytes without multiplying by `sizeof(StackType_t)`. It starts over when the task is recreated. Do not shrink stacks based only on idle values; first test the worst-case workload and leave a safety margin.

In `menuconfig → Xiaozhi Chat Application`, `CONFIG_APP_MEMORY_DIAGNOSTICS_INTERVAL_SECONDS` controls periodic sampling. Set it to `0` to disable periodic sampling while retaining boot, page, and AI-lifecycle checkpoints. The source default is in `sdkconfig.defaults`; for an existing project, the current `sdkconfig` takes precedence.

For hardware validation, exercise repeated AI enable/disable cycles and wake-word conversations, TLS reconnects, photo recognition, music/video playback, and repeated entry/exit of the camera and face-follow pages. Check whether internal `free`/`largest` remain stable in the same steady state. Wi-Fi EXTRA/SLP IRAM optimization and existing task-stack sizes are unchanged for now; adjust them only after measurement.

## SD-card layout

The application mounts the card at `/sdcard`:

| Content | Location |
| --- | --- |
| Music | Playable audio files in the root of `/sdcard` |
| Video | MP4/AVI/MJPEG files in the root of `/sdcard` |

> Note: downloaded MP4 files must be transcoded with FFmpeg before playback. If FFmpeg is not installed locally, use the [FFmpeg online tool](https://ffmpeg.gcc.ac.cn/advanced_zh.html).
>
> Parameter 1: `-y`
>
> Parameter 2:
>
> ```text
> -map 0:v:0 -vf scale=320:320 -c:v mjpeg -q:v 5 -pix_fmt yuvj420p -an -r 10 -movflags +faststart -f mp4
> ```

## Project layout

```text
main/                         application, pages, camera, audio, motion, and HTTP services
boards/tbao_s31_board/       T-Bao S31 Board Manager definition
components/                   local components (ESP-DL, face detection, board adapters, and more)
managed_components/           ESP-IDF Component Manager dependencies
patches/                      repeatable patches for managed components
assets/                       boot splash and UI assets
docs/                         design and porting notes
tests/                        Python contract tests
```

## License

Application code is Apache-2.0 unless a file states otherwise. Components, models, and asset packages retain their upstream licenses; see the corresponding component directories for details.
