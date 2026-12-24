# T-Bao-S31 小车 AI 编程地图

[English version](ai_coding_map_en.md)

<a id="projects"></a>

## 先选 Demo：是什么、怎么用、能做什么？

**保留原车功能，选 Pro；只测一个模块或从零开发，选独立 Demo。** 每行都是 `examples/` 下的一份完整固件。烧录独立 Demo 会替换当前应用，不会给 Pro 加功能。点击名称查看开发入口，首次使用看[编译与烧录](#verify)。

| Demo 目录 | 是什么 | 怎么用 | 可以用来做什么 |
|---|---|---|---|
| [T-Bao-S31_Pro-main](#routes) | 原车整机固件 | 开机进“移动”试方向；要用小智，先在“设置 → WLAN”配网，再开启 AI | 保留表情和语音，新增动作、页面或调整人脸跟随 |
| [display_touch_test](#lcd) | 屏幕和触摸测试 | 看彩条，滑过四角和中心，对照触点标记与串口坐标 | 排查花屏、触摸反向或偏移，做触屏按钮 |
| [motor_servo_web_control](#motor) | 网页电机和舵机遥控器 | 配好 Wi-Fi，架空车轮，用同网手机打开屏幕上的网址。分别试 A/B，点 `CENTER` 回中、`STOP ALL` 停止 | 确认轮向、测试舵机行程，做手机遥控车 |
| [camera_display](#camera) | 摄像头实时预览 | **接相机前**按模组选电源配置，烧录后看屏幕画面和串口帧率 | 排查黑屏、画面方向或卡顿，开发拍照功能 |
| [audio_test](#audio) | 双麦克风和扬声器测试 | 点 `MIC` 说话看电平，点 `DAC` 听测试音，`AUTO` 顺序测试 | 区分录音和播放故障，做声音强度指示器 |
| [wifi_scan_display](#wifi) | Wi-Fi 扫描与连接测试 | 不填凭据先看热点和信号；填好凭据重新编译，检查是否取得 IP | 排查搜不到热点、连不上网，选择信号好的位置 |
| [i2c_tools](#i2c) | 串口 I2C 诊断工具 | 出现 `i2c-tools>` 后，先用 `i2cconfig` 选引脚，再用 `i2cdetect` 扫描 | 查设备地址、总线超时或外设无应答 |
| [sdcard_test](#sd) | TF 卡读写校验 | 插入专用 FAT 测试卡，启动后等串口报 `SD CARD TEST: PASS`。会覆盖测试文件 | 验证写入、重挂载和读回，为照片或日志存储做准备 |
| [charger_test](#charger) | 双节电池充电测试 | **仅接符合要求的受保护 2S 电池**，用限流电源，观察电压、电流和故障。默认可能自动充电 | 排查充不进电或输入限流，不是只读电量表 |
| [factory_test](#factory) | 工厂整机自检 | 配好工位与治具，选相机型号，点 `START` 或串口发 `RUN`，按提示人工确认 | 批量验机、定位失败模块、导出 JSON 报告 |

[编译与烧录](#verify) · [独立 Demo 源码](#standalone) · [多模块组合](#combine) · [Pro 源码](#routes) · [运动与停车](#motion) · [网页接口](#web) · [排错](#debug)

**给 AI 的提示词**（替换方括号）：

```text
先读 ai_coding_map_cn.md。只改 examples/[目录名]，硬件是[板卡版本、模组]。
我想在[触发条件]时[具体行为]，遇到[停止条件]就停止，保留[已有功能]。
先核对参与编译的文件、真实接口和资源冲突；信息不够先问，不猜引脚。
给出最小修改、编译结果和验证步骤。不要自动烧录、擦除 NVS 或提交凭据。
```

<a id="verify"></a>

## 编译与烧录

使用 **ESP-IDF 6.1，目标 `esp32s31`，不是 `esp32s3`**。保留完整仓库，部分 Demo 通过相对路径复用组件。以下两组命令从仓库根目录开始，二选一。

**独立 Demo**：把 `display_touch_test` 换成表中的目录名。两个 Wi-Fi 示例在各自 `main/` 下复制 `wifi_credentials.h.example` 为 `wifi_credentials.h`，填好本地凭据后再编译；仅扫描可跳过。

```sh
cd examples/display_touch_test
idf.py --preview --build-dir build_s31 set-target esp32s31  # 仅首次，会重建配置
idf.py --preview --build-dir build_s31 build
```

**Pro**：保留工程已有的 `sdkconfig`。改过板级 YAML 时，在临时副本按 [CI 的 Board Manager 步骤](.github/workflows/build-examples.yml)重新生成，不要只修改 `components/gen_bmgr_codes/`。

```sh
cd examples/T-Bao-S31_Pro-main
idf.py --preview build
```

**烧录前先停车、断开电机动力，保存可恢复的原固件与配置。** 在刚才的工程目录中执行下列对应命令，替换 `COMx`。首次试车架空车轮，给舵机留足行程。

- 独立 Demo：`idf.py --preview --build-dir build_s31 -p COMx flash monitor`
- Pro：`idf.py --preview -p COMx flash monitor`。首次或跨工程恢复需完整烧录，[分区表](examples/T-Bao-S31_Pro-main/partitions.csv)还包含模型和表情资源。

**不要把普通文本粘贴到 Pro 串口**：[串口控制](examples/T-Bao-S31_Pro-main/main/motion_serial_debug.c)逐字符识别 `w/a/s/d`，`s` 是后退，`x`、空格或 `q` 才是停止。

<a id="standalone"></a>

## 独立 Demo：改代码从哪里入手？

除 `i2c_tools` 外，入口都是各工程的 `main/main.cpp`。新增源文件要登记到 `main/CMakeLists.txt`；版本与本地覆盖查 `main/idf_component.yml`。匿名命名空间里的函数只能在原 `.cpp` 内使用，不能只写 `extern` 跨文件调用。

<a id="lcd"></a>

### 显示与触摸

[main.cpp](examples/display_touch_test/main/main.cpp) 的 `draw_color_pattern()` 改开机画面，`touch_task()` 处理触摸。FT6336 原始坐标 0…239 经 `capture_and_scale_touch_coordinates()` 映射到 0…319，再按 [board_config.h](examples/display_touch_test/main/board_config.h) 镜像 X。**不要再缩放或翻转一次。**

例如，只标记中央 80×80 区域，在 `touch_task()` 原绘制处改为：

```cpp
if (touch_x >= 120 && touch_x < 200 && touch_y >= 120 && touch_y < 200) {
    draw_touch_marker(touch_x, touch_y);
}
```

<a id="motor"></a>

### 电机与舵机

[main.cpp](examples/motor_servo_web_control/main/main.cpp) 先初始化显示和执行器，联网后启动网页。[actuator_control.h](examples/motor_servo_web_control/main/actuator_control.h) 的 `actuator_control_apply(a, b, pulse_us, enabled)` 每次写入全部输出：A/B 各 −100…100%，舵机 1100…1900 µs，禁用也要填有效脉宽。

- `actuator_control_apply(0, 0, 1500, false)`：初始化成功后验证零输出，不会让舵机回中。
- `actuator_control_stop_all(false)`：正常停止；`true` 标记故障停车。不要用 2 秒失联保护给动作计时。**Pro 不直接用这套接口。**

<a id="camera"></a>

### 摄像头

按[模组说明](examples/camera_display/README.md)核对 [board_config.h](examples/camera_display/main/board_config.h) 的 `BOARD_CAMERA_POWER_PROFILE_OV3660` 和 `BOARD_CAMERA_OV2640_CORE_1V3`。不能接着模组轮试电压，识别型号之前就要供电。

[main.cpp](examples/camera_display/main/main.cpp)：`init_camera_power()` → `prepare_camera_io()` → `identify_camera()` → `init_camera()`。要存 JPEG，在 `esp_cam_io_parl_free_buffer()` 前复制 `frame.length` 字节；要改屏幕画面，看解码后的 RGB565 和 `display_frame()`。每个非空采集缓冲只归还一次。

<a id="audio"></a>

### 音频

[入口](examples/audio_test/main/main.cpp)用 `display_ui_init()` 取得 I2C 和 XL9555 句柄，再交给 [audio_test_start()](examples/audio_test/main/audio_test.h)。按键用 `audio_test_request(TestMode::kMic)` 等切换模式；`kIdle` 会被忽略，不是停止接口。音量条看 `on_audio_state()` 中的 `rms_dbfs`、`peak_dbfs`。独立示例是 48 kHz、双声道、16 位，别直接套用 Pro 配置。

<a id="wifi"></a>

### Wi-Fi

[启动和重连](examples/wifi_scan_display/main/wifi_test.cpp)看 `wifi_test_start()` → `scan_networks()` → `connect_to_target()`。在 `on_wifi_state()` 中按 `visible_ap_count` 遍历显示列表（最多 8 项），不是按扫描总数 `total_ap_count`。取得 IP 看 `detail`，不要混用遥控工程的 `WifiStatus`。

<a id="i2c"></a>

### I2C 串口诊断

只在 [i2c_tools](examples/i2c_tools/main/i2ctools_example_main.c) 的 `i2c-tools>` 提示符下逐行输入：

```text
i2cconfig --scl=1 --sda=0 --freq=100000
i2cdetect
```

[扫描结果](examples/i2c_tools/main/cmd_i2ctools.c)中，十六进制地址表示应答，`UU` 表示超时。相机总线改用 `--scl=4 --sda=3`，未供电、未输出时钟或未复位时可能扫不到。不要对未知设备执行 `i2cset`。

<a id="sd"></a>

### TF 卡

[run_sdcard_test()](examples/sdcard_test/main/main.cpp) 在 `/sdcard/tbao_s31_sd_test.bin` 写入 4096 字节，读回、卸载重挂后再次校验。只读需求不要调用整个测试；保留 `format_if_mount_failed=false`，关文件后再卸载。

**挂载失败先查供电**：[独立例](examples/sdcard_test/main/board_config.h)将 P10 写为 `1U << 10`，而[产测](examples/factory_test/main/board_config.h)与 [Pro](examples/T-Bao-S31_Pro-main/main/tbao_s31_board.h) 用的是 `1U << 8`。先核对板卡版本、掩码和 `SD_VDD`，不要猜位或格式化卡。

<a id="charger"></a>

### 充电

[上电前必读](examples/charger_test/README.md)：默认配置为 8.40 V、500 mA，`BOARD_CHARGER_ENABLE_ON_BOOT=1`。不适用于单节或规格不明的电池。即使禁用自动充电，程序仍会写配置寄存器。

只改显示就看 [on_charger_state()](examples/charger_test/main/main.cpp)。先检查 `data_valid`，再读 `vbat_mv`、`ichg_ma`、`fault_bits`。`power_good` 只表示输入电源状态；不要为消除提示而绕过[电池检查与禁充逻辑](examples/charger_test/main/charger_test.cpp)。

<a id="factory"></a>

### 工厂测试

按[工位说明](examples/factory_test/README.md)从 `main/factory_config.h.example` 创建本地 `factory_config.h`。仅在治具就绪后按实物发送 `CAMERA OV2640` 或 `CAMERA OV3660`，再发 `RUN`。人工确认要匹配当前测试 ID；报告取 `FACTORY_RESULT` 后的 JSON。

[factory_controller.cpp](examples/factory_test/main/factory_controller.cpp) 的 `kModules` 定义 13 项测试。新增项目需配对[执行和清理函数](examples/factory_test/main/factory_tests.h)，安全输出恢复失败必须中止。改命令解析、判定或 JSON 可先跑[主机测试](examples/factory_test/test_apps/core/host/CMakeLists.txt)。

<a id="hardware"></a>
<a id="combine"></a>

## 组合多个模块：先查资源冲突

只保留一个 `app_main()`。接线查[引脚表](docs/pinmap_cn.md)，实际宏查各工程 `board_config.h`；Pro 对照 [板级头文件](examples/T-Bao-S31_Pro-main/main/tbao_s31_board.h) 和 [Board Manager 配置](examples/T-Bao-S31_Pro-main/boards/tbao_s31_board/board_devices.yaml)。

| 组合 | 最容易出错的地方 |
|---|---|
| 触摸 + 电机 | 两边都创建 I2C0（SDA 0/SCL 1）和 XL9555。改造独立遥控的 `initialize_expander_controls()`，借用已有句柄。Pro 已有 `tbao_s31_board_get_i2c_bus()` 和 `tbao_s31_board_get_io_expander()` |
| 相机 + 电机 | 两个独立例都用 LEDC T0/C0，频率却是 20 MHz 和 20 kHz。不能只换通道。Pro 的分配是背光 T0/C0、相机 T1/C6、电机 T2/C1–4、舵机 T3/C5 |
| 音频 + 舵机 | XL9555 P05 是共享 5 V，最后一个使用者退出才能关。P07 控功放，P11 是电机使能 **bit 9，不是 GPIO11** |
| Wi-Fi + 网页 | 复用遥控工程的 `wifi_manager.cpp`，不要再启动 `wifi_test_start()` 或重复创建默认事件循环 |
| 新增 I2C 外设 | 运行时 7 位地址：XL9555 `0x22`、触摸 `0x38`、ES8389 `0x10`、ES7210 `0x40`。Pro YAML 对应 `0x44/0x70/0x20/0x80`，不能互抄。主总线 `0x28` 已被相机电源占用 |

**例：点屏后前进两秒，再点头。** 独立开发可从 `display_touch_test` 起步，移植执行器模块，先用日志模拟“按下 → 前进 → 停车 → 点头 → 释放”。触摸只发事件，由控制任务计时，不要在触摸回调里等待两秒。长按只触发一次；STOP、触摸读错或通信超时都取消剩余动作并停车。保留原车功能则用下面的 Pro 动作序列。

<a id="routes"></a>

## Pro 整车：按需求找文件

入口是 [app_main.c](examples/T-Bao-S31_Pro-main/main/app_main.c) → `esp_xiaozhi_chat_app()`。下表文件都在 `examples/T-Bao-S31_Pro-main/main/`，先核对 [CMakeLists.txt](examples/T-Bao-S31_Pro-main/main/CMakeLists.txt) 的 `SOURCES`，再跟踪调用处。

| 要改什么 | 源码入口 | 改动边界 |
|---|---|---|
| 触屏速度与按钮 | [page_motion.c](examples/T-Bao-S31_Pro-main/main/page_motion.c) | 只调前进改 `s_forward`，保留松手 `LV_EVENT_RELEASED` 和滑出 `LV_EVENT_PRESS_LOST` |
| 点头、转圈、组合动作 | [motion_behavior.c](examples/T-Bao-S31_Pro-main/main/motion_behavior.c) → `start_named_for_source()` | 触屏用 `motion_behavior_start_manual_named()`；单次 `MOTION_BEHAVIOR_ACTION_NOD` 与循环 `NOD_FULL` 不同 |
| 语音与模型工具 | `motion_behavior_on_user_text()`、[motion_mcp.c](examples/T-Bao-S31_Pro-main/main/motion_mcp.c) | 口令和 MCP 是两条路径，防止重复执行；测试“不要前进”不误触发 |
| 页面与配网 | `ui_page_manager.h` → `esp_xiaozhi_chat_app.c` 的 `s_pages[]` → `page_launcher.c` | 补齐页面注册、入口和编译清单；配网复用 `wifi_provisioning.c` |
| 人脸跟随 | [app_face_follow.cpp](examples/T-Bao-S31_Pro-main/main/app_face_follow.cpp)、`face_target_tracker.c`、[face_follow_controller.c](examples/T-Bao-S31_Pro-main/main/face_follow_controller.c) | 框抖查跟踪器，转向过冲查控制器；`FACE_FOLLOW_DEFAULT_YAW_DRIVE` 当前 `0.18f`，每次只调一个参数 |
| 拍照、录像、守护 | [app_activity.h](examples/T-Bao-S31_Pro-main/main/app_activity.h)、[app_camera.h](examples/T-Bao-S31_Pro-main/main/app_camera.h) | 用独立需求位申请相机，等待启动后抓图。正常、超时和退出都要释放已取得的 JPEG 和需求位，不能直接停别人的相机 |
| 戒指与眼镜 | `page_game.c`、`app_petlink.cpp`、`app_glass_ble.cpp` | 区分 ESP-NOW 和 BLE，保留授权、独占和失联停车，重连不自动开车 |
| 电量和低电保护 | `battery_monitor.c`、`battery_estimator.c` | 只显示电量无需移植 `charger_test`，保留低电倒计时 |

<a id="motion"></a>

### Pro 运动与停车

使用 [motion_manager.h](examples/T-Bao-S31_Pro-main/main/motion_manager.h) 的 `motion_manager_submit()` 或 `motion_manager_start_sequence()`。管理器每 20 ms 仲裁、混控、校准、限速。不要在页面中直接写 GPIO、LEDC 或调用底层 `actuator_control_apply()`。

- **单位**：`linear`、`angular` 为 −1…1，正值分别表示前进、左转。`ttl_ms` 非零；每段 `duration_ms` 为 1…10000 ms，最多 12 段。`servo_enabled=false` 也要填合法的 `servo_pulse_us`，例如 1500。MCP 的 `self.motion.drive` 用 −100…100 整数和 100…10000 ms。
- **持续控制**：触屏约每 50 ms 刷新，有效期 120 ms；Web 有效期 300 ms。跟随每 40 ms 刷新，超过 180 ms 的旧目标不能继续驱动车轮。过期后仍有制动斜坡。
- **松手与全停**：`motion_manager_clear_source()` 只撤销指定来源；其他来源仍可能控制车轮或舵机。全停先取消持续发令，必要时 `app_face_follow_stop()`，再 `motion_manager_stop_all()`。冲突查 [s_source_priority](examples/T-Bao-S31_Pro-main/main/motion_manager.c)、校准或联动独占状态。
- **轮向与速度**：普通直行输入 `0.40` 经起转补偿后目标约 51%。[轮向映射](examples/T-Bao-S31_Pro-main/main/motion_calibration.c)固定交换 A/B、反转 A，B 还可能受 NVS 影响。`pose` 是估算值，不能用于精确里程、避障或防跌落。

<a id="web"></a>

### 网页接口：先看固件，再看端口

**Pro 的 `:80/api/stop` 停的是播放器，停车用 `POST /api/stop`，端口 81。** 仅在可信局域网使用。两套运动服务均用 `GET /api/state` 读状态，提交表单而非 JSON。

| 服务 | 请求与参数 |
|---|---|
| [独立遥控 :80](examples/motor_servo_web_control/main/web_server.cpp) | `POST /api/control`：`motorA`、`motorB` 各 −100…100，`servoUs` 1100…1900，`servoEnabled` 0/1。`POST /api/stop` 全停 |
| [Pro 运动 :81](examples/T-Bao-S31_Pro-main/main/motion_web_server.cpp) | `POST /api/motion`：`x`、`y` 各 −100…100，`speed` 0…100，同上两个舵机字段，`epoch` 取状态的 `webEpoch`。`POST /api/release` 只释放 Web；遇到 `stale:true` 不重放旧方向 |
| [Pro 相机页 :80](examples/T-Bao-S31_Pro-main/main/http_preview.c) | 进相机页后 `GET /snapshot` 抓拍、`GET /stream` 预览，退页关闭服务 |

<a id="debug"></a>

## 验收与排错

- **运动改动**：悬空低速测四向、松手、滑出、退出、STOP 和断网。确认 A/B 回零、舵机释放，重连不自行恢复旧动作，再落地测试。
- **不动或停后又动**：看 `motion_manager_get_state()` 的 `available`、`faulted`、`active_source` 和序列状态。对照 `motor_diag`、`servo_diag`、`motor_pwm_diag`，再查 P11、供电和接线。寄存器读回不等于实测转速。
- **黑屏或重启**：看 `APP_CAMERA`、`reset reason`、`APP_MEMORY`。比较同一页面稳定后的 `free` 和 `largest`，不要只看历史最低值。
- **向 AI 反馈**：提供工程目录、硬件型号、IDF 版本、复现步骤、预期与实际结果、第一条错误及上下文。删除密码、令牌和配对码。编译通过不等于实车验证通过。
