#pragma once
#include "lvgl.h"
#include "app_glasslink.h"
#ifdef __cplusplus
extern "C" {
#endif
#define GLASS_STAGE_WIDTH 256
#define GLASS_STAGE_HEIGHT 112
void game_glass_control_build(lv_obj_t *root,void (*back)(void));
void game_glass_control_exit(void);
void game_glass_control_tick(uint32_t ms);
void glass_companion_reset(void);
void glass_companion_avatar(uint16_t *pixels,const app_glasslink_state_t *state,uint32_t ms);
#ifdef __cplusplus
}
#endif
