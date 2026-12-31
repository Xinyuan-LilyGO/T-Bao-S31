#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Decode one RLE-RGB565 asset stored in the mmap assets partition. */
esp_err_t app_flash_assets_decode_rle565(const char *name,
                                         uint8_t *dst,
                                         size_t dst_size);

#ifdef __cplusplus
}
#endif
