#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 启动全局串口运动调试输入，使用主控制台的标准输入。 */
esp_err_t motion_serial_debug_start(void);

#ifdef __cplusplus
}
#endif
