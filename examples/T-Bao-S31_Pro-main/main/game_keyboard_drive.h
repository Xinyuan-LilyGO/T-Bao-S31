#pragma once
#include "lvgl.h"

void game_keyboard_drive_build(lv_obj_t *root, lv_event_cb_t back);
void game_keyboard_drive_tick(uint32_t ms);
void game_keyboard_drive_exit(void);
/* A different remote-control game needs both the radio and the motors. */
void game_keyboard_drive_shutdown(void);
bool game_keyboard_drive_background(void);
