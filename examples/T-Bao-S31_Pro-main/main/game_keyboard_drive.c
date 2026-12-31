#include "game_keyboard_drive.h"
#include "app_language.h"
#include "app_petlink.h"
#include "ui_page_style.h"
#include <stdio.h>
#include <string.h>

LV_FONT_DECLARE(font_puhui_16_1);
LV_FONT_DECLARE(font_puhui_20_4);

#define MINT 0x74E2BC
#define TILE 0x202328
#define TEXT 0xF4F7F8
#define MUTED 0xB7BBC2

/* Only the link survives backgrounding. The page owns every LVGL object. */
static bool s_background;
static struct {
    lv_obj_t *status, *hint, *keys[5], *pair, *background;
    bool lit[5];
} ui;

static lv_obj_t *label(lv_obj_t *parent, int y, const char *text, uint32_t color)
{
    lv_obj_t *obj = lv_label_create(parent);
    lv_obj_set_style_text_font(obj, &font_puhui_16_1, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    lv_label_set_text(obj, text);
    lv_obj_align(obj, LV_ALIGN_TOP_MID, 0, y);
    return obj;
}

static lv_obj_t *button(lv_obj_t *root, int x, int y, int w, int h, const char *text,
                        uint32_t color, lv_event_cb_t cb, lv_event_code_t code)
{
    lv_obj_t *obj = lv_button_create(root);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    ui_page_style_apple_button(obj, color, 0x51545C, 15);
    lv_obj_add_event_cb(obj, cb, code, NULL);
    lv_obj_center(label(obj, 0, text, TEXT));
    return obj;
}

static void set_text(lv_obj_t *obj, const char *text)
{
    if (strcmp(lv_label_get_text(obj), text) != 0) lv_label_set_text(obj, text);
}

static void set_color(lv_obj_t *obj, uint32_t color)
{
    lv_color_t bg = lv_color_hex(color);
    if (!lv_color_eq(lv_obj_get_style_bg_color(obj, LV_PART_MAIN), bg))
        lv_obj_set_style_bg_color(obj, bg, 0);
}

static void stop_cb(lv_event_t *event)
{
    (void)event;
    app_petlink_stop();
}

static void background_cb(lv_event_t *event)
{
    (void)event;
    if (app_keyboard_active()) s_background = !s_background;
}

static void pair_cb(lv_event_t *event)
{
    app_petlink_state_t link;
    app_keyboard_get_state(&link);
    if (lv_event_get_code(event) == LV_EVENT_LONG_PRESSED) {
        if (link.bound) {
            s_background = false;
            app_petlink_forget();
        }
    } else if (!app_keyboard_active() || link.error != ESP_OK) {
        if (app_keyboard_active()) app_petlink_close();
        if (app_keyboard_open() != ESP_OK) s_background = false;
    } else if (link.phase == 3) {
        app_petlink_confirm();
    } else if (!link.bound) {
        app_petlink_pair();
    }
}

void game_keyboard_drive_build(lv_obj_t *root, lv_event_cb_t back)
{
    if (!app_keyboard_active()) (void)app_keyboard_open();
    lv_obj_set_style_bg_color(root, lv_color_black(), 0);
    button(root, 6, 5, 42, 34, "<", TILE, back, LV_EVENT_CLICKED);
    lv_obj_t *title = label(root, 9, app_language_text("键盘驾驶", "Keyboard Drive"), TEXT);
    lv_obj_set_style_text_font(title, &font_puhui_20_4, 0);
    ui.status = label(root, 49, "ESP-NOW", MINT);
    static const char *const zh[] = {"前进", "左转", "停车", "右转", "后退"};
    static const char *const en[] = {"Fwd", "Left", "Stop", "Right", "Back"};
    for (int i = 0; i < 5; ++i) {
        lv_obj_t *key = ui.keys[i] = lv_obj_create(root);
        lv_obj_set_pos(key, 14 + 59*i, 83);
        lv_obj_set_size(key, 56, 64);
        ui_page_style_apple_button(key, TILE, TILE, 12);
        lv_obj_clear_flag(key, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        char name[8];
        snprintf(name, sizeof(name), "K%d", i+1);
        label(key, 8, name, MUTED);
        label(key, 34, app_language_text(zh[i], en[i]), TEXT);
    }
    ui.hint = label(root, 159, "", MUTED);
    ui.pair = button(root, 14, 194, 140, 46, "", TILE, pair_cb, LV_EVENT_SHORT_CLICKED);
    lv_obj_add_event_cb(ui.pair, pair_cb, LV_EVENT_LONG_PRESSED, NULL);
    ui.background = button(root, 164, 194, 142, 46, "", TILE, background_cb, LV_EVENT_CLICKED);
    button(root, 14, 252, 292, 54, app_language_text("立即停车", "STOP"),
           0xAA373D, stop_cb, LV_EVENT_PRESSED);
    game_keyboard_drive_tick(0);
}

void game_keyboard_drive_tick(uint32_t ms)
{
    (void)ms;
    // The page manager already schedules this every 50 ms.
    if (!ui.status) return;
    app_petlink_state_t link;
    app_keyboard_get_state(&link);
    const char *status, *hint, *pair;
    char code[40];
    if (!app_keyboard_active() || link.error != ESP_OK) {
        status = app_language_text("连接异常", "Link error");
        hint = app_language_text("请重试或重新进入", "Retry or reopen the game");
        pair = app_language_text("重试", "Retry");
    } else if (link.phase == 3) {
        snprintf(code, sizeof(code), "ESP-NOW   %06lu", (unsigned long)link.code);
        status = code;
        hint = app_language_text("核对暗号，按 KEY3 并在此确认", "Match codes, press K3 and confirm");
        pair = link.confirmed ? app_language_text("等待键盘", "Waiting") : app_language_text("确认配对", "Confirm");
    } else if (!link.bound) {
        status = link.active && link.phase == 1 ? app_language_text("配对超时", "Pairing timed out") :
                 app_language_text("ESP-NOW · 寻找键盘", "ESP-NOW · Searching");
        hint = app_language_text("请启动键盘驾驶示例", "Start KeyboardDrive on keyboard");
        pair = app_language_text("重新配对", "Pair again");
    } else {
        status = !link.connected ? app_language_text("等待键盘连接", "Waiting for keyboard") :
                 link.fault ? app_language_text("运动保护", "Motion unavailable") :
                 link.locked ? app_language_text("请松开按键", "Release all keys") :
                 app_language_text("ESP-NOW · 已连接", "ESP-NOW · Connected");
        hint = app_language_text("按住驾驶，松开停车", "Hold to drive, release to stop");
        pair = app_language_text("长按解绑", "Hold to unpair");
    }
    set_text(ui.status, status);
    set_text(ui.hint, hint);
    set_text(lv_obj_get_child(ui.pair, 0), pair);
    set_text(lv_obj_get_child(ui.background, 0), s_background ?
             app_language_text("后台运行: 开", "Background: On") :
             app_language_text("后台运行: 关", "Background: Off"));
    set_color(ui.background, s_background ? 0x16634D : TILE);
    const bool active[] = {link.linear > 0, link.angular > 0, !link.linear && !link.angular,
                           link.angular < 0, link.linear < 0};
    const bool live = link.connected && link.ack_age < 500 && !link.locked && !link.fault;
    for (int i = 0; i < 5; ++i) {
        const bool lit = live && active[i];
        if (ui.lit[i] == lit) continue;
        ui.lit[i] = lit;
        const uint32_t color = lit ? (i == 2 ? 0xAA373D : 0x1E9B70) : TILE;
        const uint32_t border = lit ? (i == 2 ? 0xFF777F : 0x74E2BC) : TILE;
        set_color(ui.keys[i], color);
        lv_obj_set_style_border_color(ui.keys[i], lv_color_hex(border), 0);
    }
}

bool game_keyboard_drive_background(void) { return s_background; }

void game_keyboard_drive_shutdown(void)
{
    if (app_keyboard_active()) app_petlink_close();
    s_background = false;
}

void game_keyboard_drive_exit(void)
{
    memset(&ui, 0, sizeof(ui));
    if (!s_background) game_keyboard_drive_shutdown();
}
