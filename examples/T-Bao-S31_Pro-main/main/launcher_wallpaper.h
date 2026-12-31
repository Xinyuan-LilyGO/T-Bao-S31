#pragma once

#include "esp_err.h"
#include "lvgl.h"

#define LAUNCHER_WALLPAPER_W 320
#define LAUNCHER_WALLPAPER_H 320

#ifdef __cplusplus
extern "C" {
#endif

/* The descriptor owns a PSRAM decode buffer initialized on first use. */
esp_err_t launcher_wallpaper_prepare(void);
extern lv_image_dsc_t launcher_wallpaper;

#ifdef __cplusplus
}
#endif
