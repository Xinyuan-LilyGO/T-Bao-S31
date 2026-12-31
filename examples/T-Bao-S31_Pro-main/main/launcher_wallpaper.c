/* Compressed launcher wallpaper is packaged into the assets partition. */
#include "launcher_wallpaper.h"
#include "app_flash_assets.h"

#include "esp_heap_caps.h"

static uint8_t *s_launcher_wallpaper_data;

lv_image_dsc_t launcher_wallpaper = {
    .header.magic = LV_IMAGE_HEADER_MAGIC,
    .header.cf = LV_COLOR_FORMAT_RGB565,
    .header.flags = 0,
    .header.w = LAUNCHER_WALLPAPER_W,
    .header.h = LAUNCHER_WALLPAPER_H,
    .header.stride = LAUNCHER_WALLPAPER_W * 2,
    .data_size = LAUNCHER_WALLPAPER_W * LAUNCHER_WALLPAPER_H * 2,
    .data = NULL,
};

esp_err_t launcher_wallpaper_prepare(void)
{
    if (s_launcher_wallpaper_data != NULL) {
        return ESP_OK;
    }
    const size_t size = LAUNCHER_WALLPAPER_W * LAUNCHER_WALLPAPER_H * 2;
    s_launcher_wallpaper_data = heap_caps_malloc(
        size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_launcher_wallpaper_data == NULL) {
        s_launcher_wallpaper_data = heap_caps_malloc(size, MALLOC_CAP_8BIT);
    }
    if (s_launcher_wallpaper_data == NULL) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t ret = app_flash_assets_decode_rle565(
        "launcher_wallpaper.bin", s_launcher_wallpaper_data, size);
    if (ret != ESP_OK) {
        heap_caps_free(s_launcher_wallpaper_data);
        s_launcher_wallpaper_data = NULL;
        return ret;
    }
    launcher_wallpaper.data = s_launcher_wallpaper_data;
    return ESP_OK;
}
