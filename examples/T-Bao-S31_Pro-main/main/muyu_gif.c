/* Compressed 木鱼 frames are packaged into the assets partition. */
#include "muyu_gif.h"
#include "app_flash_assets.h"

#include <stdio.h>

const uint8_t gif_muyu_gif_durations[GIF_MUYU_GIF_FRAMES] = {70, 70, 70, 70, 70};

esp_err_t muyu_gif_load_frame(int frame, uint8_t *dst, size_t dst_size)
{
    if (frame < 0 || frame >= GIF_MUYU_GIF_FRAMES) {
        return ESP_ERR_INVALID_ARG;
    }
    char name[20];
    (void)snprintf(name, sizeof(name), "muyu_%d.bin", frame);
    return app_flash_assets_decode_rle565(name, dst, dst_size);
}
