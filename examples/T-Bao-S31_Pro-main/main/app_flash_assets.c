/* Runtime access to compressed application assets in the assets partition. */
#include "app_flash_assets.h"

#include <stdbool.h>
#include <string.h>
#include "esp_log.h"
#include "esp_mmap_assets.h"

#define TAG "APP_FLASH_ASSETS"
#define ASSET_MAX_FILES 64

static mmap_assets_handle_t s_assets;
static bool s_assets_attempted;

static esp_err_t ensure_assets(void)
{
    if (s_assets != NULL) {
        return ESP_OK;
    }
    if (s_assets_attempted) {
        return ESP_ERR_NOT_FOUND;
    }
    s_assets_attempted = true;

    mmap_assets_config_t config = {
        .partition_label = "assets",
        .max_files = ASSET_MAX_FILES,
        .checksum = 0,
        .flags = {
            .mmap_enable = 1,
            .use_fs = 0,
            .app_bin_check = 0,
            .full_check = 0,
            .metadata_check = 0,
        },
    };
    esp_err_t ret = mmap_assets_new(&config, &s_assets);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "open assets partition failed: %s", esp_err_to_name(ret));
        s_assets = NULL;
    }
    return ret;
}

static int find_asset(const char *name, const uint8_t **data, size_t *size)
{
    if (name == NULL || data == NULL || size == NULL ||
        ensure_assets() != ESP_OK) {
        return -1;
    }
    int count = mmap_assets_get_stored_files(s_assets);
    for (int i = 0; i < count; ++i) {
        const char *stored_name = mmap_assets_get_name(s_assets, i);
        if (stored_name != NULL && strcmp(stored_name, name) == 0) {
            *data = mmap_assets_get_mem(s_assets, i);
            *size = (size_t)mmap_assets_get_size(s_assets, i);
            return (*data != NULL) ? i : -1;
        }
    }
    ESP_LOGE(TAG, "asset not found: %s", name);
    return -1;
}

esp_err_t app_flash_assets_decode_rle565(const char *name,
                                         uint8_t *dst,
                                         size_t dst_size)
{
    const uint8_t *src = NULL;
    size_t src_size = 0;
    if (dst == NULL || find_asset(name, &src, &src_size) < 0) {
        return ESP_ERR_NOT_FOUND;
    }

    size_t input = 0;
    size_t output = 0;
    while (input + 4 <= src_size) {
        const uint16_t count = (uint16_t)src[input] |
                               ((uint16_t)src[input + 1] << 8);
        const uint8_t lo = src[input + 2];
        const uint8_t hi = src[input + 3];
        input += 4;
        if (count == 0 || count > (dst_size - output) / 2) {
            return ESP_ERR_INVALID_SIZE;
        }
        for (uint16_t i = 0; i < count; ++i) {
            dst[output++] = lo;
            dst[output++] = hi;
        }
    }
    if (input != src_size || output != dst_size) {
        return ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}
