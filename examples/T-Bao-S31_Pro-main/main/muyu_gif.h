#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#define GIF_MUYU_GIF_FRAMES 5
#define GIF_MUYU_GIF_W 180
#define GIF_MUYU_GIF_H 180

/* Frames are stored as compressed assets and decoded into PSRAM on demand. */
esp_err_t muyu_gif_load_frame(int frame, uint8_t *dst, size_t dst_size);
extern const uint8_t gif_muyu_gif_durations[GIF_MUYU_GIF_FRAMES];
