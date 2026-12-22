#pragma once
#include "app_petlink.h"
#ifdef __cplusplus
extern "C" {
#endif
/* 与 app_petlink 共用唯一 worker/Endpoint，不能同时打开两个页面。 */
typedef struct {
    app_petlink_state_t link;
    bool enabled, spinning;
    uint32_t spin_elapsed_ms, spin_duration_ms;
    uint8_t gesture;
} app_glasslink_state_t;
esp_err_t app_glasslink_open(void);
void app_glasslink_close(void);
void app_glasslink_pair(void);
void app_glasslink_confirm(void);
void app_glasslink_enable(void);
void app_glasslink_stop(void);
void app_glasslink_forget(void);
void app_glasslink_get_state(app_glasslink_state_t *out);
#ifdef __cplusplus
}
#endif
