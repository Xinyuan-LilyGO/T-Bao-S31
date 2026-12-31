/*
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 仅在普通任务上下文调用，不在 ISR、临界区或持有实时保护锁时采样。 */
void app_memory_log_heap(const char *checkpoint);
/* 立即记录一次事件现场；可在普通任务上下文调用，event 使用静态字符串。 */
void app_memory_log_event(const char *event);

/* 仅由 lifecycle worker 初始化和读取周期统计，不获取 UI/LCD 锁。 */
void app_memory_diagnostics_init(void);
void app_memory_sample_clock(void);
void app_memory_log_runtime(void);

/* 只更新计数，不打印。页面名必须为静态字符串，NULL 表示取锁超时。 */
void app_memory_ui_tick(const char *page);
/* LVGL 自身的输入轮询心跳，独立于 esp_timer 页面 tick。 */
void app_memory_lvgl_active(bool active);
void app_memory_lvgl_read(bool pressed);
/* 按下到 LVGL 首次读取，以及最后有效触点到手势派发，分开统计。 */
void app_memory_touch_contact(bool down);
void app_memory_gesture_dispatch(uint32_t last_touch_ms);
/* 在串行的 LCD TX 路径上成对调用，覆盖 LVGL、表情和视频。 */
void app_memory_lcd_flush(bool starting);
/* LVGL 的正常完成由 PARLIO ISR 记录。非末块或无效帧传 0。 */
void app_memory_lvgl_done_isr(int64_t frame_start_us);

/* 仅扫描当前任务，名称和栈在采样期间始终有效；剩余栈单位为字节。 */
void app_memory_log_current_task(const char *checkpoint);

/* 每个任务独占一个初始为 0 的时间戳；间隔设为 0 时关闭周期采样。 */
void app_memory_log_current_task_periodic(const char *checkpoint,
                                         int64_t *last_sample_us);

#ifdef __cplusplus
}
#endif
