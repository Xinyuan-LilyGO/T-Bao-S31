#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    bool initialized, open, connected, encrypted, authenticated;
    bool bound, authorized, input_paused, fault, locked, nod_mode;
    uint32_t rx_sequence, ack_sequence, last_control_age_ms;
    int16_t linear, angular;
    esp_err_t error;
} app_glass_ble_state_t;
esp_err_t app_glass_ble_init(void);
esp_err_t app_glass_ble_open(void);
void app_glass_ble_close(void);
void app_glass_ble_stop(void);
void app_glass_ble_set_nod_mode(bool enabled);
void app_glass_ble_forget(void);
void app_glass_ble_get_state(app_glass_ble_state_t *out);
#ifdef __cplusplus
}
#endif
