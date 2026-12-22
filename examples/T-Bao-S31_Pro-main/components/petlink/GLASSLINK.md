# GlassLink 眼镜手势控制

## 使用方式

1. 眼镜使用 T-Glass-V3 的 `examples/AstraPort` 固件，在设备设置启用手势识别。
2. 小车进入「游戏 → 眼镜手势」，眼镜进入「游戏 → 小车手势控制」。
3. 核对六位码，两端各确认一次。
4. 小车点「允许手势控制」，眼镜短按 TOUCH 开始。
5. 手势 1 前进、2 后退、3 左转、4 右转、5 单次原地转圈。

眼镜 BOOT/TOUCH 按下请求停止，长 BOOT 退出。小车底部 STOP 按下立即撤销允许，必须再次允许并在眼镜端明确开始。退出/失联不恢复旧动作。

首次先架空车轮。普通移动输入限幅约 ±0.35（不是实际车速或 PWM 上限），转圈沿用现有 3250 ms、angular=1 和加速参数，可达到满量程输出。**没有角度传感器反馈，不保证精确 360°。** 无避障/防跌落功能。

## 实现边界

- `main/page_game.c` 内新增 `SUB_GLASS`，不增加顶层 App；不修改现有芽伴渲染组件的同步副本。
- `main/game_glass_control.c` 和 `glass_companion_avatar.cpp` 负责 UI、状态和宝仔/眼镜演出。
- `main/glass_art.h` 的黑色镜框、侧面电子模块、绿色光学显示为代码像素图，参考用户提供的产品照片，不嵌入照片。
- `main/app_petlink.cpp` 共用一个 worker/Endpoint，通过 `app_glasslink.h` 提供独立 C API。原 Ring API 继续保留。
- Glass 只写 `MOTION_SOURCE_GLASS`，使用专用 session/arm/stop，所有输出经过 `motion_manager`。
- 车端停止、低电或故障撤销授权。控制超时 300 ms；转圈运动请求每次 TTL 120 ms，业务年龄达到 700 ms 取消。阈值不是机械完全停止时间。
- 动画使用单块 256×112 RGB565 PSRAM 舞台，退出先解除 LVGL 引用和缓存，再释放内存；STOP 不被弹窗遮挡。

## 协议

保持 PetLink v3 现有 Ring 帧布局、默认角色和 binding blob 布局。新增 Glass profile：

- Offer/Heartbeat/Pet：Ring 控制端 role=0、车端 role=1，Glass 控制端 role=2。
- Ring 绑定仍为 NVS `petlink/bond`，Glass 为 `glass_bond/bond`。
- Event 7 只在 Glass profile 接受，表示单次 Spin360。沿用 Event ID、ACK、HMAC、停车 epoch；仅接受年龄 -200～500 ms，重试最长 500 ms。
- 事件重复不重播；界面 STOP、退出和代次更换取消旧事件。转圈期间新方向先停车再重新授权。
- Ring/Glass 页面互斥，先完成异步 Goodbye 再切换 profile，不注册第二套 ESP-NOW 回调。车端 STA 生命周期仍由 `wifi_provisioning` 拥有。

共享协议源已同步到 T-QT-C6-main、T-Bao-S31_Pro 和 T-Glass-V3。使用 Glass 功能不要求重新烧录现有指环；车端和眼镜端需要包含这些新增功能的固件。

## 解绑

小车「… → 解除眼镜绑定 → 确认解除」。眼镜在状态页长 TOUCH，5 秒内再次长 TOUCH 确认；长 BOOT 退出取消。离线时不能保证另一端也删除，需要在另一端单独解除。保存失败可重试，不清养成或 Wi-Fi 设置。

## 验证状态

**未构建固件、未烧录、未上板；不能把源码检查视为无线稳定或机械停止证明。**

已提供输入策略和像素边界的 C++17 编译期断言，以及 Python 源码合约。用户需验证：首次配对、两端分别退出重进、快速切换芽伴/眼镜卡片、手放下、重复 5、转圈中 STOP、断电、低电、故障和离线解绑。

现有完整 `sync_companion.py --check` 还会检查芽伴渲染/字库副本；当前已有的 PetModel.h、PixelRenderer.cpp、LocaleData.inc、CompanionArt.inc 差异未在本次覆盖，协议源码单独做了三份一致性检查。
