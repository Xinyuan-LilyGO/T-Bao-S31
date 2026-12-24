# T-Bao S31

AI pet firmware for the **T-Bao S31 / ESP32-S31**. The project combines Xiaozhi voice chat, a round touch UI, camera vision, media playback, and motion control in one ESP-IDF application.

> Current status: the T-Bao S31 board configuration, camera/audio/display drivers, and application features are integrated. The code can be used to build the firmware.

[中文说明](README_cn.md) · [AI coding map](../../ai_coding_map_en.md)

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
idf.py --preview --list-targets
```

## Build and flash

Run these commands in `examples/T-Bao-S31_Pro-main/`. The checked-in `sdkconfig` already targets `esp32s31`. For board YAML changes or a clean build from defaults, follow the Board Manager branch of the [CI workflow](../../.github/workflows/build-examples.yml) in a temporary checkout.

```bash
idf.py --preview build
# Stop the car and disconnect motor power first. Replace COM12 with your port.
idf.py --preview -p COM12 flash monitor
```

### First-time provisioning and model setup

After flashing, Xiaozhi AI is disabled by default and the device can enter its offline UI without provisioning Wi-Fi. When network access is needed, open **设置 → WLAN → 重新配置 WiFi** and follow the on-screen instructions. Then open [xiaozhi.me](https://xiaozhi.me/), go to the console, choose **Add device** in the upper-right corner, and enter the six-digit code shown on the display or in the serial log to configure the cloud model.

### Voice control behavior

After boot, say **你好小智** once. The device responds, but this first response only enters the wake state and does not start a conversation. Say **你好小智** a second time; the device may not respond again, but you can then say something such as “Tell me a joke” to start the conversation. If the device later stops responding, say **你好小智** again to wake it.

### Motion calibration

The current [Motion → Calibration page](main/page_motion_calibration.c) offers **Servo MIN**. Check that the servo can move freely, then tap the circle. The preview requests 1100 µs for up to 3 seconds. Wait for motion to stop and PWM to be released before installing the gear. The servo has no holding torque after release. Saved settings persist in NVS.

[Wheel mapping](main/motion_calibration.c) swaps A/B and reverses A. B reversal can come from existing NVS settings. The current page has no wheel-direction switches. Verify all four directions with the wheels raised; do not erase NVS to change direction.

### Face-follow tuning

Use `FACE_FOLLOW` logs to distinguish detection jitter from steering overshoot. To tune steering effort, find `FACE_FOLLOW_DEFAULT_YAW_DRIVE` (currently `0.18f`) in [`main/face_follow_controller.c`](main/face_follow_controller.c). Change one parameter at a time on the same surface and load. Check centering, both turns and stopping on target loss.

## Memory diagnostics

The current player accepts MJPEG only. Idle H.264 software-decoder registration and H.264 IRAM placement are disabled; MP4/AVI files still need to be converted to MJPEG as described below. The 4 KiB text-response buffer used for photo recognition is explicitly allocated in PSRAM.

Filter the serial output for `APP_MEMORY` to view memory diagnostics:

- `boot` / `boot_ready`: before and after application initialization. At `boot_ready`, the main-task stack has not yet been reclaimed, so steady-state free memory may increase later.
- `runtime_before` / `runtime_after`: before and after AI enable/disable or language-restart lifecycle handling.
- Page name: heap state after a page transition completes.
- `periodic`: periodic sampling through the existing lifecycle worker, once every 60 seconds by default; no extra task is created.

The log format is:

```text
APP_MEMORY: periodic internal: free=<value> min=<value> largest=<value> B
APP_MEMORY: periodic internal_dma: free=<value> min=<value> largest=<value> B
APP_MEMORY: periodic psram: free=<value> min=<value> largest=<value> B
APP_MEMORY: periodic task=xiaozhi_runtime stack=internal stack_free_min=<value> B
```

All `<value>` fields are sampled byte counts, not KiB. `internal_dma` is a subset of the internal heap and must not be added to `internal`. `min` is an aggregate of each heap's historical low-water mark, not a strict system-wide minimum at one instant, and it does not recover when leaving a page. Compare `free` and `largest` in the same scenario to determine whether memory was released normally. Periodic heap logs cannot capture the minimum transient largest-contiguous-block value for every event; use low-water marks and fault-context logs as well.

Each task samples its own stack. The system is not paused, and handles for other tasks that may become invalid are not retained. Current coverage includes main-task startup completion, the page-navigation task, the lifecycle worker, battery sampling, touch dispatch, and—when accessed—motion Web status responses and camera snapshot/stream. It does not include every system task, WebSocket task, or battery-protection task. The periodic limit applies at each instrumented task's sampling points; it does not guarantee a log from every task every 60 seconds. `stack_free_min` is the minimum remaining stack since that task was created, already reported in bytes without multiplying by `sizeof(StackType_t)`. It starts over when the task is recreated. Do not shrink stacks based only on idle values; first test the worst-case workload and leave a safety margin.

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
