# T-Bao-S31 AI Coding Map

[中文版](ai_coding_map_cn.md)

<a id="projects"></a>

## Choose a demo first: what is it, how do I use it, and what is it for?

**Choose Pro to keep the complete robot firmware; choose a standalone demo to test one module or start a small project.** Every row is a complete firmware under `examples/`. Flashing a standalone demo replaces the current application; it does not add features to Pro. Open a demo name for its development entry point, then see [Build and flash](#verify).

| Demo directory | What it is | How to use it | What you can build with it |
|---|---|---|---|
| [T-Bao-S31_Pro-main](#routes) | Complete robot firmware | Open **Motion** to test directions. To use Xiaozhi, configure Wi-Fi in **Settings → WLAN**, then enable AI | Keep the face, voice, UI and motion features; add actions/pages or tune face following |
| [display_touch_test](#lcd) | Display and touch test | Check the color bars, touch the corners and center, and compare markers with serial coordinates | Diagnose display/touch orientation and offsets; build touch controls |
| [motor_servo_web_control](#motor) | Browser motor and servo controller | Configure Wi-Fi, raise the wheels, open the displayed URL from the same network; test A/B separately, use `CENTER` and `STOP ALL` | Verify wheel direction and servo travel; build a phone-controlled car |
| [camera_display](#camera) | Live camera preview | Select the power profile for the fitted camera **before connecting it**, then inspect the image and frame-rate logs | Diagnose a blank, rotated or stuttering image; build photo features |
| [audio_test](#audio) | Dual-microphone and speaker test | Press `MIC` and speak, press `DAC` to hear the test tone, or use `AUTO` | Separate recording and playback faults; build sound-level indicators |
| [wifi_scan_display](#wifi) | Wi-Fi scan and connection test | Without credentials, inspect nearby APs; with local credentials, rebuild and check the connection/IP | Diagnose discovery and connection problems; choose a good AP location |
| [i2c_tools](#i2c) | Serial I2C diagnostic tool | At the `i2c-tools>` prompt, configure pins with `i2cconfig`, then scan with `i2cdetect` | Find device addresses, bus timeouts and missing peripherals |
| [sdcard_test](#sd) | TF-card read/write check | Insert a dedicated FAT test card and wait for `SD CARD TEST: PASS`; the test file is overwritten | Verify write, remount and read-back before storing photos or logs |
| [charger_test](#charger) | Two-cell battery charger test | **Use only a protected 2S pack**, a current-limited supply, and monitor voltage/current/faults; charging may start by default | Diagnose charging and input-current limits; this is not a read-only battery meter |
| [factory_test](#factory) | Complete factory inspection firmware | Configure the station and fixture, select the camera, press `START` or send `RUN`, then follow manual prompts | Batch-test boards, locate failed modules and export a JSON report |

[Build and flash](#verify) · [Standalone source map](#standalone) · [Combining modules](#combine) · [Pro source map](#routes) · [Motion and stop behavior](#motion) · [Web APIs](#web) · [Troubleshooting](#debug)

**Prompt for an AI assistant:**

```text
Read ai_coding_map_en.md first. Modify only examples/[directory]; the hardware is [board revision/modules].
When [trigger] happens, I want [behavior], and it must stop on [stop condition]. Keep [existing features].
First check the files in the build, real APIs, and resource conflicts. Ask if information is missing; do not guess pins.
Make the smallest change and provide the build result and verification steps. Do not flash automatically, erase NVS, or commit credentials.
```

<a id="verify"></a>

## Build and flash

Use **ESP-IDF 6.1**, target **`esp32s31`**, not `esp32s3`. Keep the whole repository because some demos use relative component overrides.

**Standalone demo:** replace `display_touch_test` with any directory in the table. For either Wi-Fi demo, copy its own `main/wifi_credentials.h.example` to `main/wifi_credentials.h`, add local credentials, and rebuild. Skip this step for scan-only use.

```sh
cd examples/display_touch_test
idf.py --preview --build-dir build_s31 set-target esp32s31  # first setup only
idf.py --preview --build-dir build_s31 build
```

**Pro:** keep the checked-in `sdkconfig` for normal builds. If board YAML changes, regenerate it in a temporary copy using the [Board Manager CI steps](.github/workflows/build-examples.yml); do not edit generated files only.

```sh
cd examples/T-Bao-S31_Pro-main
idf.py --preview build
```

**Before flashing, stop the car, disconnect motor power, and save recoverable firmware/configuration.** Replace `COMx`; test with the wheels raised and leave enough servo travel.

- Standalone demo: `idf.py --preview --build-dir build_s31 -p COMx flash monitor`
- Pro: `idf.py --preview -p COMx flash monitor`. The [partition table](examples/T-Bao-S31_Pro-main/partitions.csv) also contains model and emote assets.

**Do not paste ordinary text into the Pro motion serial console.** [Serial control](examples/T-Bao-S31_Pro-main/main/motion_serial_debug.c) treats `w/a/s/d` as motion commands: `s` means reverse; `x`, space and `q` stop.

<a id="standalone"></a>

## Standalone demos: where should I start changing code?

Except for `i2c_tools`, the entry point is each project's `main/main.cpp`. Add new sources to `main/CMakeLists.txt`; check versions and local overrides in `main/idf_component.yml`. Functions inside an anonymous namespace can only be used in that `.cpp`; do not make them cross-file with a guessed `extern` declaration.

<a id="lcd"></a>

### Display and touch

In [main.cpp](examples/display_touch_test/main/main.cpp), change the boot image in `draw_color_pattern()` and touch behavior in `touch_task()`. FT6336 raw coordinates 0…239 are mapped to 0…319 by `capture_and_scale_touch_coordinates()`, then X is mirrored according to [board_config.h](examples/display_touch_test/main/board_config.h). **Do not scale or mirror them a second time.**

```cpp
// In the touch-point branch of touch_task(): keep only the center 80x80 area.
if (touch_x >= 120 && touch_x < 200 && touch_y >= 120 && touch_y < 200) {
    draw_touch_marker(touch_x, touch_y);
}
```

<a id="motor"></a>

### Motors and servo

[main.cpp](examples/motor_servo_web_control/main/main.cpp) initializes the display and actuator, then starts the web server after Wi-Fi connects. [actuator_control.h](examples/motor_servo_web_control/main/actuator_control.h) exposes `actuator_control_apply(a, b, pulse_us, enabled)`: A/B are −100…100%, servo pulse is 1100…1900 µs, and the pulse must still be valid when the servo is disabled.

- `actuator_control_apply(0, 0, 1500, false)` verifies zero output after initialization; it does not center the servo.
- `actuator_control_stop_all(false)` is a normal stop; `true` marks a failsafe stop. Do not use the 2-second heartbeat failsafe as motion timing. **Pro does not use this API directly.**

<a id="camera"></a>

### Camera

Read the [camera notes](examples/camera_display/README.md) and check `BOARD_CAMERA_POWER_PROFILE_OV3660` and `BOARD_CAMERA_OV2640_CORE_1V3` in [board_config.h](examples/camera_display/main/board_config.h). Never guess the voltage with a camera connected; choose the profile before identification.

The flow in [main.cpp](examples/camera_display/main/main.cpp) is `init_camera_power()` → `prepare_camera_io()` → `identify_camera()` → `init_camera()`. To save JPEG, copy `frame.length` bytes before `esp_cam_io_parl_free_buffer()`. To change the display, use the decoded RGB565 frame and `display_frame()`. Return every non-null capture buffer exactly once.

<a id="audio"></a>

### Audio

The [entry point](examples/audio_test/main/main.cpp) calls `display_ui_init()` to obtain the I2C and XL9555 handles, then passes them to [audio_test_start()](examples/audio_test/main/audio_test.h). Buttons call `audio_test_request(TestMode::kMic)` and the other modes; `kIdle` is ignored, not a stop API. The level display uses `rms_dbfs` and `peak_dbfs` in `on_audio_state()`. This standalone demo uses 48 kHz, stereo, 16-bit audio; do not copy Pro's audio settings blindly.

<a id="wifi"></a>

### Wi-Fi

Follow [startup and reconnect](examples/wifi_scan_display/main/wifi_test.cpp): `wifi_test_start()` → `scan_networks()` → `connect_to_target()`. In `on_wifi_state()`, iterate the visible list using `visible_ap_count` (at most 8), not the total scan count `total_ap_count`. The IP is reported in `detail`; do not mix this state with the remote-control project's `WifiStatus`.

<a id="i2c"></a>

### Serial I2C diagnostics

Enter these commands only at the `i2c-tools>` prompt from [i2ctools_example_main.c](examples/i2c_tools/main/i2ctools_example_main.c):

```text
i2cconfig --scl=1 --sda=0 --freq=100000
i2cdetect
```

In [cmd_i2ctools.c](examples/i2c_tools/main/cmd_i2ctools.c), a hexadecimal address means an acknowledged device and `UU` means a timeout. Use `--scl=4 --sda=3` for the camera bus. A camera may be absent until it has power, clock and reset. Do not run `i2cset` on an unknown device.

<a id="sd"></a>

### TF card

[run_sdcard_test()](examples/sdcard_test/main/main.cpp) writes 4096 bytes to `/sdcard/tbao_s31_sd_test.bin`, reads it back, unmounts/remounts and verifies again. For a read-only application, do not call the whole test. Keep `format_if_mount_failed=false`, close files, and unmount before exit.

**Check power first when mounting fails:** standalone [board_config.h](examples/sdcard_test/main/board_config.h) currently defines P10 as `1U << 10`, while [factory test](examples/factory_test/main/board_config.h) and [Pro](examples/T-Bao-S31_Pro-main/main/tbao_s31_board.h) use `1U << 8`. Confirm the board revision, mask and `SD_VDD`; do not guess a bit or format the card.

<a id="charger"></a>

### Charger

Read the [safety notes](examples/charger_test/README.md) before powering it. The default profile is 8.40 V and 500 mA with `BOARD_CHARGER_ENABLE_ON_BOOT=1`. It is not for single-cell or unknown batteries. Disabling automatic charging still leaves register configuration in the program.

For display-only changes, use [on_charger_state()](examples/charger_test/main/main.cpp). Check `data_valid` before using `vbat_mv`, `ichg_ma` or `fault_bits`. `power_good` reports input power only. Do not bypass the [battery checks and charge-disable logic](examples/charger_test/main/charger_test.cpp) to remove a warning.

<a id="factory"></a>

### Factory test

Follow the [station guide](examples/factory_test/README.md) and create local `main/factory_config.h` from the example. Only with the fixture ready, send `CAMERA OV2640` or `CAMERA OV3660`, then `RUN`. Manual decisions must match the active test ID; collect the JSON after `FACTORY_RESULT`.

[`kModules`](examples/factory_test/main/factory_controller.cpp) defines 13 test items. A new item needs both an execution and cleanup function in [factory_tests.h](examples/factory_test/main/factory_tests.h); failure to restore safe outputs must abort the run. For parser, state, decision or JSON changes, run the [host test](examples/factory_test/test_apps/core/host/CMakeLists.txt) first.

<a id="hardware"></a>
<a id="combine"></a>

## Combining modules: check resource conflicts first

Keep only one `app_main()`. Use the [pin map](docs/pinmap_cn.md) for wiring, each demo's `board_config.h` for actual macros, and Pro's [board header](examples/T-Bao-S31_Pro-main/main/tbao_s31_board.h) plus [Board Manager configuration](examples/T-Bao-S31_Pro-main/boards/tbao_s31_board/board_devices.yaml).

| Combination | Main trap |
|---|---|
| Touch + motor | Both standalone modules create I2C0 (SDA 0/SCL 1) and XL9555. Adapt `initialize_expander_controls()` to borrow the existing handles. Pro already provides `tbao_s31_board_get_i2c_bus()` and `tbao_s31_board_get_io_expander()` |
| Camera + motor | Both standalone demos use LEDC T0/C0, but at 20 MHz and 20 kHz. Changing only the channel is not enough. Pro assigns backlight T0/C0, camera T1/C6, motors T2/C1–4 and servo T3/C5 |
| Audio + servo | XL9555 P05 is shared 5 V; turn it off only after the last user releases it. P07 controls the amplifier. P11 is motor enable **bit 9, not GPIO11** |
| Wi-Fi + web | Reuse the remote-control project's `wifi_manager.cpp`; do not also start `wifi_test_start()` or create the default event loop twice |
| New I2C device | Runtime 7-bit addresses: XL9555 `0x22`, touch `0x38`, ES8389 `0x10`, ES7210 `0x40`. Pro YAML uses `0x44/0x70/0x20/0x80`; do not copy those values directly. Main bus `0x28` is the camera PMIC |

**Example: touch the screen, drive for two seconds, then nod.** Start from `display_touch_test`, port the actuator module, and first simulate “press → drive → stop → nod → release” with logs. Let a control task own timing; do not sleep for two seconds in the touch callback. Trigger once per press. STOP, touch-read error or communication timeout must cancel remaining steps and stop the motors. If you keep the complete robot firmware, use the Pro motion sequence APIs instead.

<a id="routes"></a>

## Pro firmware: find the right source file

The entry is [app_main.c](examples/T-Bao-S31_Pro-main/main/app_main.c) → `esp_xiaozhi_chat_app()`. The files below are under `examples/T-Bao-S31_Pro-main/main/`; first check the `SOURCES` list in [CMakeLists.txt](examples/T-Bao-S31_Pro-main/main/CMakeLists.txt), then follow the call chain.

| Change | Source entry | Boundary |
|---|---|---|
| Touch motion speed/buttons | [page_motion.c](examples/T-Bao-S31_Pro-main/main/page_motion.c) | Change `s_forward` for forward only; keep `LV_EVENT_RELEASED` and `LV_EVENT_PRESS_LOST` |
| Nod, spin and sequences | [motion_behavior.c](examples/T-Bao-S31_Pro-main/main/motion_behavior.c) → `start_named_for_source()` | Touch uses `motion_behavior_start_manual_named()`; one-shot `NOD` and looping `NOD_FULL` differ |
| Voice and model tools | `motion_behavior_on_user_text()` and [motion_mcp.c](examples/T-Bao-S31_Pro-main/main/motion_mcp.c) | Voice text and MCP are separate paths; prevent duplicate execution and test that “do not go forward” does not trigger |
| Pages and provisioning | `ui_page_manager.h` → `s_pages[]` in `esp_xiaozhi_chat_app.c` → `page_launcher.c` | Register the page, launcher entry and CMake source; reuse `wifi_provisioning.c` |
| Face following | [app_face_follow.cpp](examples/T-Bao-S31_Pro-main/main/app_face_follow.cpp), `face_target_tracker.c`, [face_follow_controller.c](examples/T-Bao-S31_Pro-main/main/face_follow_controller.c) | Check the tracker for box jitter and the controller for overshoot; current `FACE_FOLLOW_DEFAULT_YAW_DRIVE` is `0.18f`, change one parameter at a time |
| Photo, recording and guard mode | [app_activity.h](examples/T-Bao-S31_Pro-main/main/app_activity.h), [app_camera.h](examples/T-Bao-S31_Pro-main/main/app_camera.h) | Acquire a distinct camera reason, wait for startup, and release JPEG buffers and the reason on every exit path; do not stop another consumer's camera |
| Ring and glasses | `page_game.c`, `app_petlink.cpp`, `app_glass_ble.cpp` | Distinguish ESP-NOW from BLE; preserve authorization, exclusivity and disconnect stop; reconnection must not drive automatically |
| Battery and low-voltage protection | `battery_monitor.c`, `battery_estimator.c` | Do not port `charger_test` just to show battery level; keep the low-voltage countdown |

<a id="motion"></a>

### Pro motion and stop behavior

Use `motion_manager_submit()` or `motion_manager_start_sequence()` from [motion_manager.h](examples/T-Bao-S31_Pro-main/main/motion_manager.h). The manager arbitrates, mixes, calibrates and ramps every 20 ms. Do not write GPIO/LEDC or call low-level `actuator_control_apply()` from a page.

- **Units:** `linear` and `angular` are −1…1; positive means forward and left. `ttl_ms` is nonzero; each segment is 1…10000 ms and there are at most 12. `servo_enabled=false` still requires a valid `servo_pulse_us`, for example 1500. MCP `self.motion.drive` uses −100…100 integers and 100…10000 ms.
- **Continuous control:** touch refreshes about every 50 ms with a 120 ms TTL; Web uses 300 ms. Face follow refreshes every 40 ms and must not keep driving from a target older than 180 ms. Expiry still uses the brake ramp.
- **Release vs. all stop:** `motion_manager_clear_source()` removes only that source; another source may still control the wheels or servo. Stop continuous senders first, call `app_face_follow_stop()` when needed, then `motion_manager_stop_all()`. Check `s_source_priority`, calibration and exclusive-session state in [motion_manager.c](examples/T-Bao-S31_Pro-main/main/motion_manager.c).
- **Wheel mapping and speed:** normal `linear=0.40` reaches about 51% target output because of the breakaway minimum. [Wheel mapping](examples/T-Bao-S31_Pro-main/main/motion_calibration.c) swaps A/B and reverses A; B may also come from NVS. `pose` is an estimate, not precise odometry, obstacle avoidance or fall protection.

<a id="web"></a>

### Web APIs: identify the firmware and port first

**Pro's `:80/api/stop` stops the media player. To stop motion, use `POST /api/stop` on port 81.** Use these services only on a trusted LAN. Both motion services read `GET /api/state` and accept form fields, not JSON.

| Service | Requests and parameters |
|---|---|
| [Standalone remote :80](examples/motor_servo_web_control/main/web_server.cpp) | `POST /api/control`: `motorA`, `motorB` −100…100, `servoUs` 1100…1900, `servoEnabled` 0/1. `POST /api/stop` stops all |
| [Pro motion :81](examples/T-Bao-S31_Pro-main/main/motion_web_server.cpp) | `POST /api/motion`: `x`, `y` −100…100, `speed` 0…100, the same servo fields, and `epoch` from `webEpoch`. `POST /api/release` releases Web only; on `stale:true`, do not replay the old direction |
| [Pro camera :80](examples/T-Bao-S31_Pro-main/main/http_preview.c) | After entering the camera page, `GET /snapshot` captures and `GET /stream` previews; leaving the page stops the service |

<a id="debug"></a>

## Verification and troubleshooting

- **Motion changes:** test slowly with the wheels raised: four directions, release, slide-out, page exit, STOP and disconnect. Confirm A/B return to zero and servo PWM is released; reconnect must not replay the old command.
- **No motion or motion after stop:** inspect `available`, `faulted`, `active_source` and sequence state from `motion_manager_get_state()`. Compare `motor_diag`, `servo_diag` and `motor_pwm_diag`, then check P11, power and wiring. A register read-back is not a measured waveform or speed.
- **Blank screen or reboot:** inspect `APP_CAMERA`, `reset reason` and `APP_MEMORY`; compare `free` and `largest` after the same page reaches steady state instead of relying only on historical minimums.
- **When asking an AI for help:** provide the project directory, hardware/module, IDF version, reproduction steps, expected/actual result and the first error with context. Remove passwords, tokens and pairing codes. A successful build is not a successful physical test.
