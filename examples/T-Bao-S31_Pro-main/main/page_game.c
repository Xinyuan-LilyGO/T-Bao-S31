/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * Mini-game launcher for the ESP-VoCat-S31 "喵伴" pet.
 *
 * The page shows a black launcher with app-style icons for 2048 and the
 * wooden-fish game. Tapping an icon starts that game inside this same page.
 * Black background, white text (project-wide dark theme).
 */
#include "page_game.h"

#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "app_sfx.h"
#include "app_language.h"
#include "esp_xiaozhi_chat_display.h"
#include "font_awesome_symbols.h"
#include "lvgl.h"
#include "page_launcher.h"
#include "ui_page_style.h"
#include "launcher_icons.h"
#include "game_pet_companion.h"
#include "game_glass_control.h"
#include "game_keyboard_drive.h"
#include "app_glass_ble.h"
#include "CompanionTheme.h"

#define BG lv_color_black()
#define FG lv_color_white()

LV_FONT_DECLARE(font_puhui_16_1);
LV_FONT_DECLARE(font_puhui_20_4);

/* --- sub-game state ------------------------------------------------------ */
typedef enum { SUB_LAUNCHER, SUB_2048, SUB_MUYU, SUB_COMPANION, SUB_GLASS, SUB_GLASS_BLE, SUB_KEYBOARD } sub_t;
static sub_t s_sub = SUB_LAUNCHER;
static void sub_show(sub_t s);
static void sub_launcher_cb(lv_event_t *e);

/* ==================== 敲木鱼 (merit counter) ==================== */
#define MUYU_MERITS_MAX 99999
#define MUYU_IMG_SZ 180
static int  s_muyu_merits = 0;
static lv_obj_t *s_muyu_btn = NULL;
static lv_obj_t *s_muyu_counter = NULL;
static lv_obj_t *s_muyu_hint = NULL;
static lv_obj_t *s_muyu_fx = NULL;        /* "+1" float label */
static lv_obj_t *s_muyu_img = NULL;       /* animated wooden-fish image */
static int s_muyu_frame = 0;              /* current GIF frame index */
static uint8_t *s_muyu_pixels = NULL;
static lv_image_dsc_t s_muyu_dsc = {0};

/* --- Glass IMU drive scene --- */
static lv_obj_t *s_glass_ble_status = NULL;
static lv_obj_t *s_glass_ble_nod = NULL;
static lv_obj_t *s_glass_ble_action = NULL;
static lv_obj_t *s_glass_ble_details = NULL;
static lv_obj_t *s_glass_ble_hint = NULL;
static lv_obj_t *s_glass_ble_canvas = NULL;
static uint16_t *s_glass_ble_pixels = NULL;

static void glass_ble_release_scene(void)
{
    /* The LVGL canvas borrows the pixel buffer. Destroy it first. */
    if (s_glass_ble_canvas != NULL) {
        lv_obj_delete(s_glass_ble_canvas);
        s_glass_ble_canvas = NULL;
    }
    if (s_glass_ble_pixels != NULL) {
        heap_caps_free(s_glass_ble_pixels);
        s_glass_ble_pixels = NULL;
    }
}

static void glass_ble_gesture_scene(const app_glass_ble_state_t *state, uint32_t ms)
{
    if (s_glass_ble_pixels == NULL || state == NULL) return;
    app_glasslink_state_t view = {0};
    view.enabled = state->authorized;
    view.link.connected = state->connected;
    view.link.bound = state->encrypted;
    view.link.active = state->open;
    view.link.confirmed = state->authorized;
    view.link.locked = !state->authorized;
    view.link.fault = state->fault;
    view.link.linear = state->linear;
    view.link.angular = state->angular;
    view.link.input_paused = state->input_paused;
    view.link.ack_seq = state->ack_sequence;
    view.link.ack_age = state->last_control_age_ms;
    view.link.phase = state->authorized ? 5 : state->connected ? 4 : 1;
    glass_companion_avatar(s_glass_ble_pixels, &view, ms);
}


#define GRID_N      4
#define CELL_GAP    5
#define CELL_BASE   5
static int      s_board[GRID_N][GRID_N];
static int      s_score = 0;
static bool     s_over  = false;
static bool     s_won   = false;
static lv_obj_t *s_cells[GRID_N][GRID_N] = {{0}};
static lv_obj_t *s_score_label = NULL;
static lv_obj_t *s_msg_label = NULL;
static lv_obj_t *s_grid = NULL;

/* --- launcher widgets --- */
static lv_obj_t *s_launcher = NULL;
static lv_obj_t *s_companion_card_status = NULL;

/* ==================== helpers ==================== */

/* ==================== 2048 logic ==================== */

static void spawn_tile(void)
{
    int empty[GRID_N * GRID_N][2];
    int n = 0;
    for (int r = 0; r < GRID_N; r++) {
        for (int c = 0; c < GRID_N; c++) {
            if (s_board[r][c] == 0) {
                empty[n][0] = r;
                empty[n][1] = c;
                n++;
            }
        }
    }
    if (n == 0) {
        return;
    }
    int idx = rand() % n;
    s_board[empty[idx][0]][empty[idx][1]] = (rand() % 10 == 0) ? 4 : 2;
}

static bool can_move_2048(void)
{
    for (int r = 0; r < GRID_N; r++) {
        for (int c = 0; c < GRID_N; c++) {
            if (s_board[r][c] == 0) {
                return true;
            }
            if (c + 1 < GRID_N && s_board[r][c] == s_board[r][c + 1]) {
                return true;
            }
            if (r + 1 < GRID_N && s_board[r][c] == s_board[r + 1][c]) {
                return true;
            }
        }
    }
    return false;
}

static bool slide_line(int line[GRID_N], int dir)
{
    int tmp[GRID_N] = {0};
    int idx = 0;
    if (dir == 0 || dir == 2) {
        for (int i = 0; i < GRID_N; i++) {
            if (line[i] != 0) {
                if (idx > 0 && tmp[idx - 1] == line[i]) {
                    tmp[idx - 1] *= 2;
                    s_score += tmp[idx - 1];
                } else {
                    tmp[idx++] = line[i];
                }
            }
        }
    } else {
        for (int i = GRID_N - 1; i >= 0; i--) {
            if (line[i] != 0) {
                if (idx > 0 && tmp[GRID_N - idx] == line[i]) {
                    tmp[GRID_N - idx] *= 2;
                    s_score += tmp[GRID_N - idx];
                } else {
                    idx++;
                    tmp[GRID_N - idx] = line[i];
                }
            }
        }
    }
    bool changed = memcmp(line, tmp, sizeof(tmp)) != 0;
    memcpy(line, tmp, sizeof(tmp));
    return changed;
}

static bool move_2048(ui_gesture_t g)
{
    bool changed = false;
    if (g == UI_GESTURE_SWIPE_LEFT || g == UI_GESTURE_SWIPE_RIGHT) {
        int dir = (g == UI_GESTURE_SWIPE_LEFT) ? 0 : 1;
        for (int r = 0; r < GRID_N; r++) {
            changed |= slide_line(s_board[r], dir);
        }
    } else {
        int dir = (g == UI_GESTURE_SWIPE_UP) ? 2 : 3;
        for (int c = 0; c < GRID_N; c++) {
            int line[GRID_N];
            for (int r = 0; r < GRID_N; r++) {
                line[r] = s_board[r][c];
            }
            if (slide_line(line, dir)) {
                changed = true;
            }
            for (int r = 0; r < GRID_N; r++) {
                s_board[r][c] = line[r];
            }
        }
    }
    return changed;
}

/* Dopamine (bright candy) tile palette — 2048. */
static lv_color_t tile_color(int v)
{
    switch (v) {
    case 0:     return lv_color_hex(0x2E2E3E);
    case 2:     return lv_color_hex(0x7C5CBF);   /* purple  */
    case 4:     return lv_color_hex(0x4C8CFF);   /* blue    */
    case 8:     return lv_color_hex(0x00B8A9);   /* teal    */
    case 16:    return lv_color_hex(0x3DDC84);   /* green   */
    case 32:    return lv_color_hex(0xF9CB3F);   /* yellow  */
    case 64:    return lv_color_hex(0xFF9800);   /* orange  */
    case 128:   return lv_color_hex(0xFF7043);   /* deep orange */
    case 256:   return lv_color_hex(0xFF5E7E);   /* pink    */
    case 512:   return lv_color_hex(0xE040FB);   /* magenta */
    case 1024:  return lv_color_hex(0x2979FF);   /* vivid blue */
    default:    return lv_color_hex(0xFFD600);   /* gold    */
    }
}

static void refresh_2048(void)
{
    char buf[12];
    for (int r = 0; r < GRID_N; r++) {
        for (int c = 0; c < GRID_N; c++) {
            int v = s_board[r][c];
            if (v > 0) {
                snprintf(buf, sizeof(buf), "%d", v);
                lv_label_set_text_fmt(lv_obj_get_child(s_cells[r][c], 0), "%s", buf);
            } else {
                lv_label_set_text(lv_obj_get_child(s_cells[r][c], 0), "");
            }
            lv_obj_set_style_bg_color(s_cells[r][c], tile_color(v), 0);
        }
    }
    if (s_score_label) {
        lv_label_set_text_fmt(s_score_label,
                              app_language_is_english() ? "Score %d" : "分数 %d",
                              s_score);
    }
    if (s_msg_label) {
        if (s_over) {
            lv_label_set_text(s_msg_label, app_language_text("游戏结束", "Game over"));
            lv_obj_clear_flag(s_msg_label, LV_OBJ_FLAG_HIDDEN);
        } else if (s_won) {
            lv_label_set_text(s_msg_label, app_language_text("2048 达成！", "2048 reached!"));
            lv_obj_clear_flag(s_msg_label, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_msg_label, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void restart_2048(void)
{
    memset(s_board, 0, sizeof(s_board));
    s_score = 0;
    s_over = false;
    s_won = false;
    spawn_tile();
    spawn_tile();
    refresh_2048();
}

static void build_2048(lv_obj_t *parent)
{
    /* Grid ~210x210 (smaller per user request: the old 300px grid didn't fit
     * on the 360px round screen). Title + score in one row, back button at the
     * bottom. */
    int avail = 210;
    int cell_size = (avail - 2 * CELL_BASE - (GRID_N - 1) * CELL_GAP) / GRID_N;
    s_grid = lv_obj_create(parent);
    lv_obj_set_size(s_grid, avail, avail);
    lv_obj_align(s_grid, LV_ALIGN_TOP_MID, 0, 40);
    lv_obj_set_style_bg_color(s_grid, lv_color_hex(0x232332), 0);
    lv_obj_set_style_border_width(s_grid, 0, 0);
    lv_obj_set_style_radius(s_grid, 10, 0);
    lv_obj_set_style_pad_all(s_grid, CELL_BASE, 0);

    for (int r = 0; r < GRID_N; r++) {
        for (int c = 0; c < GRID_N; c++) {
            lv_obj_t *cell = lv_obj_create(s_grid);
            lv_obj_set_size(cell, cell_size, cell_size);
            lv_obj_set_pos(cell, CELL_BASE + c * (cell_size + CELL_GAP),
                           CELL_BASE + r * (cell_size + CELL_GAP));
            lv_obj_set_style_radius(cell, 6, 0);
            lv_obj_set_style_border_width(cell, 0, 0);
            lv_obj_set_style_bg_color(cell, tile_color(0), 0);
            lv_obj_set_style_bg_opa(cell, LV_OPA_COVER, 0);
            lv_obj_set_style_shadow_width(cell, 0, 0);
            lv_obj_t *lab = lv_label_create(cell);
            lv_label_set_text(lab, "");
            lv_obj_set_style_text_align(lab, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_style_text_color(lab, lv_color_white(), 0);
            lv_obj_set_style_text_font(lab, LV_FONT_DEFAULT, 0);
            lv_obj_center(lab);
            s_cells[r][c] = cell;
        }
    }

    lv_obj_t *title = lv_label_create(parent);
    lv_label_set_text(title, "2048");
    lv_obj_set_style_text_color(title, FG, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 4);
    s_score_label = lv_label_create(parent);
    lv_label_set_text(s_score_label, app_language_text("分数 0", "Score 0"));
    lv_obj_set_style_text_color(s_score_label, FG, 0);
    lv_obj_align(s_score_label, LV_ALIGN_TOP_MID, 0, 4);
    lv_obj_set_style_translate_x(s_score_label, 72, 0);
    s_msg_label = lv_label_create(parent);
    lv_obj_set_style_text_color(s_msg_label, lv_color_hex(0xFF5E7E), 0);
    lv_obj_align(s_msg_label, LV_ALIGN_TOP_MID, 0, 330);
    lv_obj_add_flag(s_msg_label, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *back = lv_btn_create(parent);
    lv_obj_set_size(back, 56, 26);
    lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -2);
    lv_obj_set_style_radius(back, 13, 0);
    lv_obj_set_style_bg_color(back, lv_color_hex(0x3A3A4A), 0);
    lv_obj_add_event_cb(back, sub_launcher_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *bl = lv_label_create(back);
    lv_label_set_text(bl, app_language_text("返回", "Back"));
    lv_obj_set_style_text_color(bl, FG, 0);
    lv_obj_center(bl);
}

/* ==================== 敲木鱼 (merit counter) ==================== */

#include "muyu_gif.h"

/* Point the shared image descriptor at GIF frame `idx`. */
static void muyu_set_frame(int idx)
{
    if (s_muyu_img == NULL) {
        return;
    }
    s_muyu_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    s_muyu_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    s_muyu_dsc.header.w = GIF_MUYU_GIF_W;
    s_muyu_dsc.header.h = GIF_MUYU_GIF_H;
    s_muyu_dsc.data_size = GIF_MUYU_GIF_W * GIF_MUYU_GIF_H * 2;
    if (s_muyu_pixels == NULL) {
        s_muyu_pixels = heap_caps_malloc(s_muyu_dsc.data_size,
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_muyu_pixels == NULL) {
            s_muyu_pixels = heap_caps_malloc(s_muyu_dsc.data_size,
                                             MALLOC_CAP_8BIT);
        }
    }
    if (s_muyu_pixels == NULL ||
        muyu_gif_load_frame(idx, s_muyu_pixels, s_muyu_dsc.data_size) != ESP_OK) {
        return;
    }
    s_muyu_dsc.data = s_muyu_pixels;
    lv_image_set_src(s_muyu_img, &s_muyu_dsc);
}

/* Advance the wooden-fish animation one frame (driven by page_game_on_tick). */
static void muyu_next_frame(void)
{
    if (s_muyu_img == NULL) {
        return;
    }
    s_muyu_frame = (s_muyu_frame + 1) % GIF_MUYU_GIF_FRAMES;
    muyu_set_frame(s_muyu_frame);
}

static void muyu_scale_exec(void *obj, int32_t val)
{
    lv_obj_t *b = (lv_obj_t *)obj;
    if (b) {
        lv_obj_set_style_transform_scale(b, val, 0);
    }
}

/* "+1" float-up label, then hide. Runs on LVGL task (LV_ANIM uses the same). */
static void muyu_fx_ready_cb(lv_anim_t *a)
{
    lv_obj_t *l = (lv_obj_t *)a->var;
    if (l) {
        lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
    }
}

/* "+1" label floats up; hidden by the ready callback. Fading is optional and
 * cheap enough to skip — the quick move already reads as a "pop". */
static void muyu_fx_exec(void *obj, int32_t val)
{
    lv_obj_t *l = (lv_obj_t *)obj;
    if (l) {
        lv_obj_set_style_translate_y(l, val, 0);
    }
}

static void muyu_click_cb(lv_event_t *e)
{
    (void)e;
    s_muyu_merits++;
    if (s_muyu_merits > MUYU_MERITS_MAX) {
        s_muyu_merits = 1;
    }
    if (s_muyu_counter) {
        lv_label_set_text_fmt(s_muyu_counter,
                              app_language_is_english() ? "Merit %d" : "功德 %d",
                              s_muyu_merits);
    }
    /* Wood-block tap sound + squash animation. NOTE: LVGL9 transform_scale
     * uses 256 == 100%, so a squash is 256 -> ~224 (not 920/1000 which would
     * zoom the button to ~4x and blow the whole screen up). Pivot at the
     * button centre so it just "presses" in place. */
    app_sfx_play(APP_SFX_TAP);
    if (s_muyu_btn) {
        lv_obj_set_style_transform_pivot_x(s_muyu_btn, lv_pct(50), 0);
        lv_obj_set_style_transform_pivot_y(s_muyu_btn, lv_pct(50), 0);
        lv_obj_set_style_transform_scale(s_muyu_btn, 224, 0);
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, s_muyu_btn);
        lv_anim_set_exec_cb(&a, muyu_scale_exec);
        lv_anim_set_values(&a, 224, 256);
        lv_anim_set_time(&a, 140);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_start(&a);
    }
    /* "功德+1" floats up from the fish (translate_y relative to its base
     * position, so the absolute layout stays put). */
    if (s_muyu_fx) {
        lv_obj_clear_flag(s_muyu_fx, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_translate_y(s_muyu_fx, 0, 0);
        lv_anim_t f;
        lv_anim_init(&f);
        lv_anim_set_var(&f, s_muyu_fx);
        lv_anim_set_exec_cb(&f, muyu_fx_exec);
        lv_anim_set_values(&f, 0, -46);
        lv_anim_set_time(&f, 700);
        lv_anim_set_path_cb(&f, lv_anim_path_ease_out);
        lv_anim_set_ready_cb(&f, muyu_fx_ready_cb);
        lv_anim_start(&f);
    }
}

static void muyu_tap_cb(lv_event_t *e)
{
    muyu_click_cb(e);
}

static void build_muyu(lv_obj_t *parent)
{
    s_muyu_merits = 0;
    s_muyu_frame = 0;

    lv_obj_t *title = lv_label_create(parent);
    lv_label_set_text(title, app_language_text("敲木鱼 · 功德无量", "Wooden fish · endless merit"));
    lv_obj_set_style_text_color(title, FG, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 4);

    /* Wooden fish image button (animated GIF frames). */
    s_muyu_btn = lv_btn_create(parent);
    lv_obj_set_size(s_muyu_btn, MUYU_IMG_SZ + 24, MUYU_IMG_SZ + 24);
    lv_obj_align(s_muyu_btn, LV_ALIGN_CENTER, 0, -10);
    lv_obj_set_style_radius(s_muyu_btn, 20, 0);
    lv_obj_set_style_bg_color(s_muyu_btn, lv_color_hex(0x2A2118), 0);
    lv_obj_set_style_bg_color(s_muyu_btn, lv_color_hex(0x3A2A1A), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(s_muyu_btn, 0, 0);
    lv_obj_add_event_cb(s_muyu_btn, muyu_tap_cb, LV_EVENT_CLICKED, NULL);
    s_muyu_img = lv_image_create(s_muyu_btn);
    lv_obj_set_size(s_muyu_img, MUYU_IMG_SZ, MUYU_IMG_SZ);
    lv_obj_center(s_muyu_img);
    muyu_set_frame(0);   /* show frame 0 + configure the descriptor */

    /* Merit counter (below the fish). */
    s_muyu_counter = lv_label_create(parent);
    lv_label_set_text(s_muyu_counter, app_language_text("功德 0", "Merit 0"));
    lv_obj_set_style_text_color(s_muyu_counter, lv_color_hex(0xFFD700), 0);
    lv_obj_align(s_muyu_counter, LV_ALIGN_CENTER, 0, 108);

    /* "+1" float label (starts hidden, above the fish). */
    s_muyu_fx = lv_label_create(parent);
    lv_label_set_text(s_muyu_fx, app_language_text("功德 +1", "Merit +1"));
    lv_obj_set_style_text_color(s_muyu_fx, lv_color_hex(0xFFD700), 0);
    lv_obj_align(s_muyu_fx, LV_ALIGN_CENTER, 0, -96);
    lv_obj_add_flag(s_muyu_fx, LV_OBJ_FLAG_HIDDEN);

    s_muyu_hint = lv_label_create(parent);
    lv_label_set_text(s_muyu_hint, app_language_text("点击木鱼 功德+1", "Tap the fish for +1 merit"));
    lv_obj_set_style_text_color(s_muyu_hint, lv_color_hex(0x888888), 0);
    lv_obj_align(s_muyu_hint, LV_ALIGN_TOP_MID, 0, 222);

    lv_obj_t *back = lv_btn_create(parent);
    lv_obj_set_size(back, 56, 26);
    lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -2);
    lv_obj_set_style_radius(back, 13, 0);
    lv_obj_set_style_bg_color(back, lv_color_hex(0x3A3A4A), 0);
    lv_obj_add_event_cb(back, sub_launcher_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *bl = lv_label_create(back);
    lv_label_set_text(bl, app_language_text("返回", "Back"));
    lv_obj_set_style_text_color(bl, FG, 0);
    lv_obj_center(bl);
}

/* ==================== Launcher ==================== */

static lv_obj_t *make_icon_btn(lv_obj_t *parent, const char *emoji, const char *title,
                               lv_event_cb_t cb, uint32_t color)
{
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_set_size(b, 138, 68);
    ui_page_style_apple_button(b, color, 0xD1D1D6, 20);
    lv_obj_set_style_border_color(b, lv_color_hex(color), 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *e = lv_label_create(b);
    lv_label_set_text(e, emoji);
    lv_obj_set_style_text_align(e, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(e, LV_ALIGN_LEFT_MID, 12, 0);

    lv_obj_t *t = lv_label_create(b);
    lv_label_set_text(t, app_language_text(title, NULL));
    lv_obj_set_style_text_color(t, lv_color_hex(0x1C1C1E), 0);
    lv_obj_align(t, LV_ALIGN_LEFT_MID, 52, 0);
    return b;
}

static void icon_2048_cb(lv_event_t *e)
{
    (void)e;
    app_sfx_play(APP_SFX_TAP);
    sub_show(SUB_2048);
    restart_2048();
}

static void icon_muyu_cb(lv_event_t *e)
{
    (void)e;
    app_sfx_play(APP_SFX_TAP);
    sub_show(SUB_MUYU);
}

static void icon_companion_cb(lv_event_t *event)
{
    (void)event;
    sub_show(SUB_COMPANION);
}
static void icon_keyboard_cb(lv_event_t *event)
{
    (void)event;
    sub_show(SUB_KEYBOARD);
}
static void icon_glass_cb(lv_event_t *event)
{
    (void)event;
    sub_show(SUB_GLASS);
}
static void icon_glass_ble_cb(lv_event_t *event)
{
    (void)event;
    sub_show(SUB_GLASS_BLE);
    (void)app_glass_ble_open();
}
static void glass_ble_stop_cb(lv_event_t *event)
{
    (void)event;
    app_glass_ble_stop();
}
static void glass_ble_nod_cb(lv_event_t *event)
{
    (void)event;
    app_glass_ble_state_t state;
    app_glass_ble_get_state(&state);
    app_glass_ble_set_nod_mode(!state.nod_mode);
}

static void companion_back(void)
{
    sub_show(SUB_LAUNCHER);
}

static void build_launcher(lv_obj_t *parent)
{
    s_launcher = lv_obj_create(parent);
    lv_obj_set_size(s_launcher, LV_HOR_RES, LV_VER_RES);
    ui_page_style_apple_root(s_launcher);

    lv_obj_t *back = ui_page_make_back_button(s_launcher);
    ui_page_style_apple_back_button(back);
    /* Apple header variant keeps the shared ui_page_make_header_image() contract. */
    ui_page_make_header_image_apple(s_launcher, &launcher_icon_game, "游戏", "选择玩法");

    lv_obj_t *row = lv_obj_create(s_launcher);
    lv_obj_set_size(row, LV_HOR_RES - 20, 252);
    lv_obj_set_pos(row, 10, 58);
    lv_obj_set_layout(row, LV_LAYOUT_NONE);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);

    lv_obj_t *tile_2048 = make_icon_btn(row, "🔢", "2048", icon_2048_cb, 0xDDEBFF);
    lv_obj_set_height(tile_2048, 48);
    lv_obj_set_pos(tile_2048, 0, 0);
    lv_obj_t *tile_muyu = make_icon_btn(row, "🪵", app_language_text("敲木鱼", "Wooden fish"), icon_muyu_cb, 0xFFF1D6);
    lv_obj_set_height(tile_muyu, 48);
    lv_obj_set_pos(tile_muyu, 150, 0);

    lv_obj_t *companion = make_icon_btn(row, "o_o", app_language_text("芽伴同行", "Pet Ring"), icon_companion_cb, 0xFFF9E8);
    lv_obj_set_size(companion, 292, 58);
    lv_obj_set_pos(companion, 0, 54);
    ui_page_style_apple_button(companion, 0xFFF9E8, 0xF1E2B7, 20);
    lv_obj_set_style_text_color(lv_obj_get_child(companion, 0), lv_color_hex(0x5A8A5B), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(companion, 1), lv_color_hex(0x363E43), 0);
    lv_obj_set_style_translate_y(lv_obj_get_child(companion, 1), -16, 0);
    s_companion_card_status = lv_label_create(companion);
    lv_obj_set_style_text_color(s_companion_card_status, lv_color_hex(0x6E6E73), 0);
    lv_obj_align(s_companion_card_status, LV_ALIGN_LEFT_MID, 52, 3);
    lv_label_set_text(s_companion_card_status, app_language_text("点击连接指环", "Connect your ring"));
    lv_obj_t *companion_hint = lv_label_create(companion);
    lv_obj_set_style_text_font(companion_hint, &font_puhui_16_1, 0);
    lv_obj_set_style_text_color(companion_hint, lv_color_hex(0x6E6E73), 0);
    lv_obj_align(companion_hint, LV_ALIGN_LEFT_MID, 52, 20);
    lv_label_set_text(companion_hint, app_language_text("请连接T-QT-C6以开始游戏", "Connect T-QT-C6 to start"));

    lv_obj_t *glass = make_icon_btn(row, "[o-o]", app_language_text("眼镜手势", "Glass Gesture"), icon_glass_cb, 0xE3F1F2);
    lv_obj_set_size(glass, 292, 40);
    lv_obj_set_pos(glass, 0, 118);
    lv_obj_set_style_text_color(lv_obj_get_child(glass, 0), lv_color_hex(0x1C1C1E), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(glass, 1), lv_color_hex(0x1C1C1E), 0);

    lv_obj_t *ble = make_icon_btn(row, "IMU", app_language_text("眼镜IMU驾驶", "Glasses IMU Drive"), icon_glass_ble_cb, 0xE9E2FF);
    lv_obj_set_size(ble, 292, 40);
    lv_obj_set_pos(ble, 0, 164);
    lv_obj_set_style_text_color(lv_obj_get_child(ble, 0), lv_color_hex(0x1C1C1E), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(ble, 1), lv_color_hex(0x1C1C1E), 0);

    const bool running = game_keyboard_drive_background();
    lv_obj_t *keyboard = make_icon_btn(row, "KB", running ?
        app_language_text("键盘驾驶 · 后台运行", "Keyboard · Running") :
        app_language_text("键盘驾驶", "Keyboard Drive"), icon_keyboard_cb, running ? 0xB7ECCE : 0xD6F5EB);
    lv_obj_set_size(keyboard, 292, 40);
    lv_obj_set_pos(keyboard, 0, 210);
    lv_obj_set_style_text_color(lv_obj_get_child(keyboard, 0), lv_color_hex(0x1C1C1E), 0);
}

/* --- sub switching ------------------------------------------------------- */

static void sub_launcher_cb(lv_event_t *e)
{
    (void)e;
    app_sfx_play(APP_SFX_TAP);
    sub_show(SUB_LAUNCHER);
}

static void sub_show(sub_t s)
{
    if (s_sub == SUB_KEYBOARD) game_keyboard_drive_exit();
    if (s_sub == SUB_COMPANION) game_pet_companion_exit();
    if (s_sub == SUB_GLASS) game_glass_control_exit();
    if (s_sub == SUB_GLASS_BLE) {
        app_glass_ble_close();
        glass_ble_release_scene();
    }
    s_companion_card_status = NULL;
    s_glass_ble_status = NULL;
    s_glass_ble_nod = NULL;
    s_glass_ble_action = NULL;
    s_glass_ble_details = NULL;
    s_glass_ble_hint = NULL;
    if (s == SUB_COMPANION || s == SUB_GLASS || s == SUB_GLASS_BLE)
        game_keyboard_drive_shutdown();
    s_sub = s;
    lv_obj_t *root = esp_xiaozhi_chat_display_page_root();
    if (root == NULL) {
        return;
    }
    lv_obj_clean(root);
    ui_page_style_root(root);
    lv_obj_set_style_bg_color(root, BG, 0);
    lv_obj_set_style_text_color(root, FG, 0); // 恢复深色父页，避免同行浅色主题污染其他游戏。
    if (s == SUB_LAUNCHER) {
        build_launcher(root);
    } else if (s == SUB_2048) {
        build_2048(root);
    } else if (s == SUB_KEYBOARD) {
        game_keyboard_drive_build(root, sub_launcher_cb);
    } else if (s == SUB_GLASS) {
        game_glass_control_build(root, companion_back);
    } else if (s == SUB_GLASS_BLE) {
        lv_obj_set_style_bg_color(root, lv_color_hex(PET_THEME_PAPER), 0);
        lv_obj_set_style_text_color(root, lv_color_hex(PET_THEME_INK), 0);
        lv_obj_t *back = lv_btn_create(root);
        lv_obj_set_size(back, 42, 34);
        lv_obj_set_pos(back, 6, 5);
        ui_page_style_apple_button(back, 0xE5E5EA, 0xD1D1D6, 17);
        lv_obj_add_event_cb(back, sub_launcher_cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *back_label = lv_label_create(back);
        lv_label_set_text(back_label, "<");
        lv_obj_center(back_label);
        lv_obj_t *title = lv_label_create(root);
        lv_label_set_text(title, app_language_text("眼镜IMU驾驶", "Glasses IMU Drive"));
        lv_obj_set_style_text_color(title, lv_color_hex(PET_THEME_INK), 0);
        lv_obj_set_style_text_font(title, &font_puhui_20_4, 0);
        lv_obj_align(title, LV_ALIGN_TOP_MID, 14, 8);
        s_glass_ble_status = lv_label_create(root);
        lv_obj_set_size(s_glass_ble_status, 292, 24);
        lv_obj_set_pos(s_glass_ble_status, 14, 40);
        lv_obj_set_style_text_align(s_glass_ble_status, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(s_glass_ble_status, lv_color_hex(PET_THEME_INK), 0);
        lv_label_set_text(s_glass_ble_status, app_language_text("正在寻找眼镜…", "Looking for glasses..."));
        s_glass_ble_pixels = heap_caps_calloc(GLASS_STAGE_WIDTH * GLASS_STAGE_HEIGHT, sizeof(uint16_t),
                                              MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_glass_ble_pixels != NULL) {
            s_glass_ble_canvas = lv_canvas_create(root);
            if (s_glass_ble_canvas != NULL) {
                lv_canvas_set_buffer(s_glass_ble_canvas, s_glass_ble_pixels, GLASS_STAGE_WIDTH, GLASS_STAGE_HEIGHT,
                                     LV_COLOR_FORMAT_RGB565);
                lv_obj_align(s_glass_ble_canvas, LV_ALIGN_TOP_MID, 0, 62);
            } else {
                glass_ble_release_scene();
            }
        }
        s_glass_ble_action = lv_label_create(root);
        lv_obj_set_size(s_glass_ble_action, 292, 22);
        lv_obj_set_pos(s_glass_ble_action, 14, 174);
        lv_obj_set_style_text_align(s_glass_ble_action, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(s_glass_ble_action, lv_color_hex(PET_THEME_INK), 0);
        lv_label_set_text(s_glass_ble_action, app_language_text("保持头部平稳，按 BOOT 开始", "Hold still, press BOOT to start"));
        s_glass_ble_details = lv_label_create(root);
        lv_obj_set_size(s_glass_ble_details, 292, 20);
        lv_obj_set_pos(s_glass_ble_details, 14, 197);
        lv_obj_set_style_text_align(s_glass_ble_details, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(s_glass_ble_details, lv_color_hex(PET_THEME_MUTED), 0);
        lv_label_set_text(s_glass_ble_details, app_language_text("BLE · ACK · IMU", "BLE · ACK · IMU"));
        lv_obj_t *nod = lv_btn_create(root);
        lv_obj_set_size(nod, 140, 54);
        lv_obj_set_pos(nod, 14, 221);
        ui_page_style_apple_button(nod, 0xDDEBFF, 0xB8D7FF, 18);
        lv_obj_set_style_border_color(nod, lv_color_hex(PET_THEME_LINE), 0);
        lv_obj_add_event_cb(nod, glass_ble_nod_cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *nod_label = lv_label_create(nod);
        lv_label_set_text(nod_label, app_language_text("点头模式", "Nod mode"));
        lv_obj_set_style_text_color(nod_label, lv_color_black(), 0);
        lv_obj_center(nod_label);
        s_glass_ble_nod = nod;
        lv_obj_t *stop = lv_btn_create(root);
        lv_obj_set_size(stop, 140, 54);
        lv_obj_set_pos(stop, 166, 221);
        ui_page_style_apple_button(stop, 0xFFDBD7, 0xFFB8B2, 18);
        lv_obj_set_style_border_color(stop, lv_color_hex(PET_THEME_LINE), 0);
        lv_obj_add_event_cb(stop, glass_ble_stop_cb, LV_EVENT_PRESSED, NULL);
        lv_obj_t *label = lv_label_create(stop);
        lv_label_set_text(label, app_language_text("停止并锁定控制", "STOP & LOCK"));
        lv_obj_set_style_text_color(label, lv_color_hex(PET_THEME_INK), 0);
        lv_obj_center(label);
        s_glass_ble_hint = lv_label_create(root);
        lv_obj_set_size(s_glass_ble_hint, 292, 20);
        lv_obj_set_pos(s_glass_ble_hint, 14, LV_VER_RES - 23);
        lv_obj_set_style_text_align(s_glass_ble_hint, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(s_glass_ble_hint, lv_color_hex(0x6E6E73), 0);
        lv_label_set_text(s_glass_ble_hint,
                          app_language_text("请连接T-Glass-P4使用", "Connect T-Glass-P4 to use"));
    } else if (s == SUB_COMPANION) {
        game_pet_companion_build(root, companion_back);
    } else {
        build_muyu(root);
    }
}

/* --- page callbacks ------------------------------------------------------ */

esp_err_t page_game_on_enter(void)
{
    lv_obj_t *root = esp_xiaozhi_chat_display_page_root();
    if (root == NULL) {
        return ESP_FAIL;
    }
    sub_show(SUB_LAUNCHER);
    app_sfx_play(APP_SFX_PAGE);
    return ESP_OK;
}

esp_err_t page_game_on_exit(void)
{
    if (s_sub == SUB_KEYBOARD) game_keyboard_drive_exit();
    if (s_sub == SUB_COMPANION) game_pet_companion_exit();
    if (s_sub == SUB_GLASS) game_glass_control_exit();
    if (s_sub == SUB_GLASS_BLE) {
        app_glass_ble_close();
        glass_ble_release_scene();
    }
    /* The page manager clears the page root on the next switch; any static
     * pointers into the widgets we built become dangling. Reset the sub-game
     * state and all cached widget pointers so a later tick / gesture can
     * never dereference a freed LVGL object (that caused Load access fault
     * crashes while switching pages). */
    s_sub = SUB_LAUNCHER;
    s_launcher = NULL;
    s_companion_card_status = NULL;
    s_glass_ble_status = NULL;
    s_glass_ble_nod = NULL;
    s_glass_ble_action = NULL;
    s_glass_ble_details = NULL;
    s_glass_ble_hint = NULL;
    s_grid = NULL;
    s_score_label = NULL;
    s_msg_label = NULL;
    s_muyu_btn = NULL;
    s_muyu_counter = NULL;
    s_muyu_hint = NULL;
    s_muyu_fx = NULL;
    s_muyu_img = NULL;
    s_muyu_frame = 0;
    if (s_muyu_pixels != NULL) {
        heap_caps_free(s_muyu_pixels);
        s_muyu_pixels = NULL;
    }
    for (int i = 0; i < GRID_N; i++) {
        for (int j = 0; j < GRID_N; j++) {
            s_cells[i][j] = NULL;
        }
    }
    return ESP_OK;
}

bool page_game_on_gesture(ui_gesture_t g)
{
    if (s_sub == SUB_KEYBOARD || s_sub == SUB_COMPANION || s_sub == SUB_GLASS || s_sub == SUB_GLASS_BLE) {
        if (g == UI_GESTURE_SWIPE_RIGHT) companion_back();
        return g != UI_GESTURE_TAP;
    }
    if (s_sub == SUB_2048 && s_grid == NULL) {
        return false;
    }
    if (s_sub == SUB_2048) {
        if (s_over) {
            if (g == UI_GESTURE_TAP) {
                restart_2048();
            }
            return false;   /* let swipe navigate back */
        }
        switch (g) {
        case UI_GESTURE_SWIPE_LEFT:
        case UI_GESTURE_SWIPE_RIGHT:
        case UI_GESTURE_SWIPE_UP:
        case UI_GESTURE_SWIPE_DOWN:
            if (move_2048(g)) {
                app_sfx_play(APP_SFX_TAP);
                spawn_tile();
                for (int r = 0; r < GRID_N && !s_won; r++) {
                    for (int c = 0; c < GRID_N; c++) {
                        if (s_board[r][c] == 2048) {
                            s_won = true;
                            break;
                        }
                    }
                }
                if (!can_move_2048()) {
                    s_over = true;
                }
            }
            refresh_2048();
            return true;
        default:
            return false;
        }
    }
    return false;
}

void page_game_on_tick(uint32_t ms)
{
    if (s_sub == SUB_KEYBOARD) game_keyboard_drive_tick(ms);
    if (s_sub == SUB_COMPANION) game_pet_companion_tick(ms);
    if (s_sub == SUB_GLASS) game_glass_control_tick(ms);
    if (s_sub == SUB_GLASS_BLE) {
        app_glass_ble_state_t state;
        app_glass_ble_get_state(&state);
        if (s_glass_ble_status != NULL) {
            const char *text = !state.open ? app_language_text("未开启", "Not open") :
                state.locked ? app_language_text("已锁定，请退出后重新进入", "Locked: reopen this card") :
                !state.connected ? app_language_text("等待眼镜连接", "Waiting for glasses") :
                !state.encrypted ? app_language_text("已连接，正在配对", "Connected, pairing") :
                state.fault ? app_language_text("控制被拒绝，已停车", "Motion rejected; parked") :
                state.nod_mode ? app_language_text("点头模式已开启", "Nod mode enabled") :
                !state.ack_sequence ? app_language_text("等待控制握手", "Waiting for control probe") :
                !state.authorized ? app_language_text("已连接，按眼镜 BOOT 开始", "Press BOOT on glasses") :
                state.input_paused ? app_language_text("输入暂停", "Input paused") :
                app_language_text("控制中", "Driving");
            lv_label_set_text(s_glass_ble_status, text);
        }
        if (s_glass_ble_nod != NULL) {
            lv_label_set_text(lv_obj_get_child(s_glass_ble_nod, 0),
                state.nod_mode ? app_language_text("退出点头模式", "Exit nod mode") :
                                 app_language_text("点头模式", "Nod mode"));
        }
        glass_ble_gesture_scene(&state, ms);
        if (s_glass_ble_action != NULL) {
            const char *action;
            if (!state.connected) action = app_language_text("等待眼镜连接", "Waiting for glasses");
            else if (!state.encrypted) action = app_language_text("正在配对…", "Pairing…");
            else if (state.fault) action = app_language_text("控制被拒绝，已停车", "Motion rejected; parked");
            else if (!state.authorized) action = app_language_text("保持头部平稳，按眼镜 BOOT", "Hold still, press BOOT");
            else if (state.input_paused) action = app_language_text("输入暂停", "Input paused");
            else if (state.angular > 180) action = app_language_text("旁白：向左转弯！", "Bao: turning left!");
            else if (state.angular < -180) action = app_language_text("旁白：向右转弯！", "Bao: turning right!");
            else if (state.linear > 180) action = app_language_text("旁白：出发！", "Bao: let's go!");
            else if (state.linear < -180) action = app_language_text("旁白：慢慢倒车。", "Bao: backing up gently.");
            else action = app_language_text("旁白：保持中立。", "Bao: holding position.");
            lv_label_set_text(s_glass_ble_action, action);
        }
        if (s_glass_ble_details != NULL) {
            char details[96];
            snprintf(details, sizeof(details), "BLE  ACK %lu  %lums   L %+04d A %+04d",
                (unsigned long)state.ack_sequence,
                (unsigned long)state.last_control_age_ms,
                (int)state.linear, (int)state.angular);
            lv_label_set_text(s_glass_ble_details, details);
        }
        if (s_glass_ble_canvas != NULL) lv_obj_invalidate(s_glass_ble_canvas);
    }
    if (s_sub == SUB_LAUNCHER && s_companion_card_status != NULL) {
        app_petlink_state_t state;
        app_petlink_get_state(&state);
        lv_label_set_text(s_companion_card_status, state.error != ESP_OK ?
            app_language_text("联动暂不可用", "Link unavailable") : state.connected ?
            app_language_text("伙伴已连接", "Companion connected") : state.bound ?
            app_language_text("等待伙伴连接", "Waiting for ring") :
            app_language_text("点击连接指环", "Connect your ring"));
    }
    /* Wooden-fish GIF animation. */
    if (s_sub == SUB_MUYU && s_muyu_img != NULL) {
        static uint32_t s_muyu_last = 0;
        uint32_t dur = (s_muyu_frame < GIF_MUYU_GIF_FRAMES)
                       ? gif_muyu_gif_durations[s_muyu_frame] : 80;
        if (dur < 20) dur = 80;
        if (ms - s_muyu_last >= dur) {
            s_muyu_last = ms;
            muyu_next_frame();
        }
    }
}

const ui_page_t page_game = {
    .id = PAGE_GAME,
    .name = "game",
    .on_enter = page_game_on_enter,
    .on_exit = page_game_on_exit,
    .on_gesture = page_game_on_gesture,
    .on_tick = page_game_on_tick,
};
