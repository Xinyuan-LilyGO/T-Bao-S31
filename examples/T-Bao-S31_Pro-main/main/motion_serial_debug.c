#include "motion_serial_debug.h"

#include <ctype.h>
#include <stdbool.h>
#include <unistd.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "actuator_control.h"
#include "motion_manager.h"

#define MOTION_SERIAL_COMMAND_TTL_MS 700U
#define MOTION_SERIAL_COMMAND_RAMP_MS 120U
#define MOTION_SERIAL_READ_DELAY_MS 20U

static const char *TAG = "MOTION_SERIAL";
static TaskHandle_t s_task;

static bool submit_drive_command(char command)
{
    motion_request_t request = {
        .linear = 0.0f,
        .angular = 0.0f,
        .ttl_ms = MOTION_SERIAL_COMMAND_TTL_MS,
        .ramp_ms = MOTION_SERIAL_COMMAND_RAMP_MS,
        .servo_pulse_us = ACTUATOR_SERVO_PULSE_CENTER_US,
        .servo_enabled = false,
    };

    switch (command) {
    case 'w':
        request.linear = 0.70f;
        break;
    case 'a':
        request.angular = 0.70f;
        break;
    case 's':
        request.linear = -0.60f;
        break;
    case 'd':
        request.angular = -0.70f;
        break;
    default:
        return false;
    }

    const esp_err_t ret = motion_manager_submit(MOTION_SOURCE_SERIAL, &request);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "command '%c' rejected: %s", command, esp_err_to_name(ret));
        return false;
    }
    ESP_LOGI(TAG, "command '%c': linear=%.2f angular=%.2f", command,
             request.linear, request.angular);
    return true;
}

static void serial_debug_task(void *arg)
{
    (void)arg;
    ESP_LOGI(TAG, "ready: w=forward a=left s=back d=right x/space/q=stop");

    for (;;) {
        unsigned char value;
        if (read(STDIN_FILENO, &value, 1) != 1) {
            vTaskDelay(pdMS_TO_TICKS(MOTION_SERIAL_READ_DELAY_MS));
            continue;
        }

        const char command = (char)tolower((unsigned char)value);
        switch (command) {
        case 'w':
        case 'a':
        case 's':
        case 'd':
            (void)submit_drive_command(command);
            break;
        case 'x':
        case 'q':
        case ' ':
            motion_manager_clear_source(MOTION_SOURCE_SERIAL);
            motion_manager_stop_all();
            ESP_LOGI(TAG, "serial stop");
            break;
        case '\r':
        case '\n':
        case '\t':
            break;
        default:
            ESP_LOGI(TAG, "unknown command '%c'; use w/a/s/d or x/space/q",
                     isprint((unsigned char)command) ? command : '?');
            break;
        }
    }
}

esp_err_t motion_serial_debug_start(void)
{
    if (s_task != NULL) {
        return ESP_OK;
    }

    const BaseType_t ret = xTaskCreatePinnedToCoreWithCaps(
        serial_debug_task, "motion_serial", 2048, NULL, 4, &s_task,
        tskNO_AFFINITY, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (ret != pdPASS) {
        s_task = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
