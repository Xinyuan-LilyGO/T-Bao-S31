#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "motion_math.h"
#include "motion_calibration.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MOTION_SOURCE_NONE = -1,
    MOTION_SOURCE_EXPRESSION = 0,
    MOTION_SOURCE_VOICE,
    MOTION_SOURCE_MCP,
    MOTION_SOURCE_TOUCH,
    MOTION_SOURCE_WEB,
    MOTION_SOURCE_SAFETY,
    MOTION_SOURCE_FOLLOW,
    MOTION_SOURCE_CALIBRATION,
    MOTION_SOURCE_RING,
    MOTION_SOURCE_GLASS,
    MOTION_SOURCE_SERIAL,
    MOTION_SOURCE_COUNT,
} motion_source_t;

#define MOTION_MAX_SEGMENTS 12

typedef struct {
    float linear;
    float angular;
    uint32_t ttl_ms;
    uint32_t ramp_ms;
    int servo_pulse_us;
    bool servo_enabled;
} motion_request_t;

typedef struct {
    float linear;
    float angular;
    uint32_t duration_ms;
    uint32_t ramp_ms;
    int servo_pulse_us;
    bool servo_enabled;
} motion_segment_t;

typedef struct {
    motion_pose_t pose;
    motion_twist_t requested_twist;
    motion_twist_t limited_twist;
    int current_motor_a_percent;
    int current_motor_b_percent;
    int current_servo_pulse_us;
    bool servo_enabled;
    int target_motor_a_percent;
    int target_motor_b_percent;
    bool boundary_limited;
    bool available;
    bool faulted;
    bool failsafe_active;
    bool sequence_active;
    bool manual_servo_loop_active;
    motion_source_t active_source;
    size_t sequence_index;
    size_t sequence_count;
} motion_state_t;

esp_err_t motion_manager_init(void);
void motion_manager_stop(void);
esp_err_t motion_manager_submit(motion_source_t source,
                                const motion_request_t *request);
void motion_manager_clear_source(motion_source_t source);
/* 禁用时一并撤销这些来源的请求/序列，防止迟到的回调重新占用 PWM。 */
void motion_manager_set_sources_enabled(uint32_t source_mask, bool enabled);
esp_err_t motion_manager_start_sequence(motion_source_t source,
                                         const motion_segment_t *segments,
                                         size_t count);
/* 触屏舵机循环：首段只走一次，中间各段循环，主动停止时才走末段。 */
esp_err_t motion_manager_start_manual_servo_loop(const motion_segment_t *segments,
                                                 size_t count);
/* 有循环在运行时切换到末段并返回 true；没有循环时不影响其他动作。 */
bool motion_manager_stop_manual_servo_loop(void);
void motion_manager_stop_all(void);
void motion_manager_reset_pose(void);
void motion_manager_get_state(motion_state_t *out_state);
/* 同行子游戏持有独占权；失联保持独占，退出时清除旧请求而不恢复旧动作。 */
esp_err_t motion_manager_ring_session(bool active);
esp_err_t motion_manager_ring_arm(void);
void motion_manager_ring_stop(void);
/* GlassLink 与 RingLink 使用独立的运动来源和授权令牌。 */
esp_err_t motion_manager_glass_session(bool active);
esp_err_t motion_manager_glass_arm(void);
void motion_manager_glass_stop(void);

/* 校准期间只接收校准/安全请求，其他来源恢复后必须提交新的请求。 */
esp_err_t motion_manager_calibration_begin(motion_calibration_t *out_config);
esp_err_t motion_manager_calibration_preview(const motion_calibration_t *config);
/* 保存仅从内部 RAM 栈的 UI 回调调用；取消不写 NVS。 */
esp_err_t motion_manager_calibration_finish(bool save);
void motion_manager_get_calibration(motion_calibration_t *out_config);

#ifdef __cplusplus
}
#endif
