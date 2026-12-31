#include "game_glass_control.h"
#include <stdio.h>
#include <string.h>
#include "app_language.h"
#include "motion_manager.h"
#include "esp_heap_caps.h"
#include "CompanionTheme.h"
#include "ui_page_style.h"
#include "src/misc/cache/instance/lv_image_cache.h"

LV_FONT_DECLARE(font_puhui_16_1);
LV_FONT_DECLARE(font_puhui_20_4);
static lv_obj_t *s_root,*s_status,*s_action,*s_primary,*s_image,*s_popup,*s_details;
static uint16_t *s_pixels;
static lv_image_dsc_t s_descriptor;
static void (*s_back)(void);
static uint32_t s_tick;
static bool s_scroll,s_chain_h,s_chain_v;
static int32_t s_scroll_x,s_scroll_y;
static esp_err_t s_error;
static lv_obj_t *label(lv_obj_t *parent,int x,int y,int w,int h,const char *text) {
    lv_obj_t *obj=lv_label_create(parent);
    lv_obj_set_pos(obj,x,y); lv_obj_set_size(obj,w,h);
    lv_obj_set_style_text_font(obj,&font_puhui_16_1,0);
    lv_obj_set_style_text_color(obj,lv_color_hex(PET_THEME_INK),0);
    lv_label_set_long_mode(obj,LV_LABEL_LONG_DOT);
    lv_label_set_text(obj,text); return obj;
}
static lv_obj_t *button(lv_obj_t *parent,int x,int y,int w,int h,const char *text,uint32_t color,lv_event_cb_t cb,lv_event_code_t event) {
    lv_obj_t *obj=lv_button_create(parent); lv_obj_set_pos(obj,x,y); lv_obj_set_size(obj,w,h);
    ui_page_style_button(obj,color,PET_THEME_GOLD,14);
    lv_obj_set_style_border_color(obj,lv_color_hex(PET_THEME_LINE),0);
    lv_obj_add_event_cb(obj,cb,event,NULL);
    lv_obj_t *caption=label(obj,0,0,w-8,22,text);
    lv_obj_set_style_text_align(caption,LV_TEXT_ALIGN_CENTER,0); lv_obj_center(caption);
    return obj;
}
static void dismiss(lv_event_t *event) {
    (void)event;
    if(s_popup) lv_obj_delete(s_popup);
    s_popup=s_details=NULL;
}
static lv_obj_t *panel(const char *title) {
    dismiss(NULL);
    s_popup=lv_obj_create(s_root); lv_obj_set_pos(s_popup,12,48); lv_obj_set_size(s_popup,296,208);
    lv_obj_set_style_pad_all(s_popup,0,0); lv_obj_set_style_radius(s_popup,18,0);
    lv_obj_set_style_bg_color(s_popup,lv_color_hex(PET_THEME_WHITE),0);
    lv_obj_set_style_border_color(s_popup,lv_color_hex(PET_THEME_LINE),0);
    lv_obj_clear_flag(s_popup,LV_OBJ_FLAG_SCROLLABLE);
    label(s_popup,14,10,268,25,title);
    return s_popup;
}
static void stop_cb(lv_event_t *event) {
    (void)event; app_glasslink_stop(); motion_manager_stop_all();
}
static void back_cb(lv_event_t *event) {
    (void)event; app_glasslink_stop(); if(s_back) s_back();
}
static void primary_cb(lv_event_t *event) {
    (void)event;
    app_glasslink_state_t state; app_glasslink_get_state(&state);
    if(s_error!=ESP_OK) { s_error=app_glasslink_open(); return; }
    if(state.link.phase==3) app_glasslink_confirm();
    else if(!state.link.bound) app_glasslink_pair();
    else if(state.link.connected) {
        if(state.enabled) app_glasslink_stop(); else app_glasslink_enable();
    }
}
static void forget_confirm(lv_event_t *event) { (void)event; app_glasslink_forget(); dismiss(NULL); }
static void forget_cb(lv_event_t *event) {
    (void)event;
    app_glasslink_stop();
    lv_obj_t *p=panel(app_language_text("解除眼镜绑定？","Remove glasses pairing?"));
    label(p,14,44,268,24,app_language_text("只解除眼镜，不影响指环。","Ring pairing stays unchanged."));
    label(p,14,75,268,24,app_language_text("离线时需在另一端也解绑。","If offline, remove on both ends."));
    button(p,12,145,125,44,app_language_text("取消","Cancel"),PET_THEME_BLUE,dismiss,LV_EVENT_CLICKED);
    button(p,153,145,125,44,app_language_text("确认解除","Remove"),PET_THEME_PINK,forget_confirm,LV_EVENT_CLICKED);
}
static void details_cb(lv_event_t *event) {
    (void)event;
    lv_obj_t *p=panel(app_language_text("眼镜连接详情","GlassLink details"));
    s_details=label(p,14,42,268,110,""); lv_label_set_long_mode(s_details,LV_LABEL_LONG_WRAP);
    button(p,12,156,266,36,app_language_text("返回","Back"),PET_THEME_BLUE,dismiss,LV_EVENT_CLICKED);
}
static void menu_cb(lv_event_t *event) {
    (void)event;
    if(s_popup) { dismiss(NULL); return; }
    lv_obj_t *p=panel(app_language_text("眼镜与宝仔","Glasses & Bao"));
    button(p,14,44,264,40,app_language_text("连接详情","Connection details"),PET_THEME_BLUE,details_cb,LV_EVENT_CLICKED);
    button(p,14,94,264,40,app_language_text("解除眼镜绑定","Remove glasses pairing"),PET_THEME_PINK,forget_cb,LV_EVENT_CLICKED);
    button(p,14,146,264,40,app_language_text("返回","Back"),PET_THEME_MINT,dismiss,LV_EVENT_CLICKED);
}
void game_glass_control_build(lv_obj_t *root,void (*back)(void)) {
    s_root=root; s_back=back; s_tick=0;
    s_scroll=lv_obj_has_flag(root,LV_OBJ_FLAG_SCROLLABLE);
    s_chain_h=lv_obj_has_flag(root,LV_OBJ_FLAG_SCROLL_CHAIN_HOR);
    s_chain_v=lv_obj_has_flag(root,LV_OBJ_FLAG_SCROLL_CHAIN_VER);
    s_scroll_x=lv_obj_get_scroll_x(root); s_scroll_y=lv_obj_get_scroll_y(root);
    lv_obj_scroll_to(root,0,0,LV_ANIM_OFF);
    ui_page_style_root(root); lv_obj_clear_flag(root,LV_OBJ_FLAG_SCROLLABLE|LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_set_style_bg_color(root,lv_color_hex(PET_THEME_PAPER),0);
    lv_obj_set_style_text_color(root,lv_color_hex(PET_THEME_INK),0);
    button(root,6,5,42,34,"<",PET_THEME_MINT,back_cb,LV_EVENT_CLICKED);
    lv_obj_t *title=label(root,56,8,208,28,app_language_text("眼镜手势控制","Glasses & Bao"));
    lv_obj_set_style_text_font(title,&font_puhui_20_4,0); lv_obj_set_style_text_align(title,LV_TEXT_ALIGN_CENTER,0);
    button(root,272,5,42,34,"...",PET_THEME_BLUE,menu_cb,LV_EVENT_CLICKED);
    s_status=label(root,14,40,292,22,app_language_text("正在寻找眼镜…","Looking for glasses..."));
    lv_obj_set_style_text_align(s_status,LV_TEXT_ALIGN_CENTER,0);
    s_pixels=heap_caps_calloc(GLASS_STAGE_WIDTH*GLASS_STAGE_HEIGHT,sizeof(uint16_t),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(s_pixels) {
        s_descriptor=(lv_image_dsc_t){0}; s_descriptor.header.magic=LV_IMAGE_HEADER_MAGIC;
        s_descriptor.header.cf=LV_COLOR_FORMAT_RGB565; s_descriptor.header.w=GLASS_STAGE_WIDTH;
        s_descriptor.header.h=GLASS_STAGE_HEIGHT; s_descriptor.header.stride=GLASS_STAGE_WIDTH*2;
        s_descriptor.data_size=GLASS_STAGE_WIDTH*GLASS_STAGE_HEIGHT*2; s_descriptor.data=(const uint8_t*)s_pixels;
        s_image=lv_image_create(root); lv_obj_set_pos(s_image,32,62); lv_image_set_src(s_image,&s_descriptor);
    } else label(root,24,100,272,45,app_language_text("舞台内存不足，仍可连接。","No picture memory; link still works."));
    s_action=label(root,14,174,292,22,"");
    lv_obj_set_style_text_align(s_action,LV_TEXT_ALIGN_CENTER,0);
    lv_obj_t *legend=label(root,14,197,292,20,app_language_text("1前 2后 3左 4右 5转圈","1 Fwd 2 Back 3 Left 4 Right 5 Spin"));
    lv_obj_set_style_text_align(legend,LV_TEXT_ALIGN_CENTER,0);
    s_primary=button(root,14,218,292,44,app_language_text("寻找眼镜","Find glasses"),PET_THEME_MINT,primary_cb,LV_EVENT_CLICKED);
    button(root,14,266,292,46,app_language_text("停止并锁定控制","STOP & LOCK"),PET_THEME_PINK,stop_cb,LV_EVENT_PRESSED);
    glass_companion_reset(); s_error=app_glasslink_open();
}
void game_glass_control_exit(void) {
    app_glasslink_close(); dismiss(NULL);
    if(s_image) lv_image_set_src(s_image,NULL);
    if(s_pixels) { lv_image_cache_drop(&s_descriptor); heap_caps_free(s_pixels); s_pixels=NULL; }
    if(s_root) {
        lv_obj_set_style_bg_color(s_root,lv_color_black(),0); lv_obj_set_style_text_color(s_root,lv_color_white(),0);
        if(s_scroll) lv_obj_add_flag(s_root,LV_OBJ_FLAG_SCROLLABLE);
        if(s_chain_h) lv_obj_add_flag(s_root,LV_OBJ_FLAG_SCROLL_CHAIN_HOR);
        if(s_chain_v) lv_obj_add_flag(s_root,LV_OBJ_FLAG_SCROLL_CHAIN_VER);
        lv_obj_scroll_to(s_root,s_scroll_x,s_scroll_y,LV_ANIM_OFF);
    }
    s_root=s_status=s_action=s_primary=s_image=NULL; s_back=NULL;
}
void game_glass_control_tick(uint32_t ms) {
    if(!s_status || ms-s_tick<66) return;
    s_tick=ms;
    app_glasslink_state_t s; app_glasslink_get_state(&s);
    const char *status;
    if(s_error!=ESP_OK || s.link.error!=ESP_OK) status=app_language_text("连接忙，稍后重试","Link busy; retrying");
    else if(s.link.unpair==5) status=app_language_text("解绑保存失败，请重试","Unpair save failed; retry");
    else if(s.link.unpair==3) status=app_language_text("本机已解绑，对方未确认","Removed here; peer unconfirmed");
    else if(s.link.unpair==2 || s.link.unpair==4) status=app_language_text("眼镜绑定已解除","Glasses pairing removed");
    else if(s.link.phase==3) status=app_language_text("核对两端验证码并确认","Check code on both devices");
    else if(!s.link.connected) status=app_language_text("等待眼镜 · ESP-NOW","Waiting for glasses / ESP-NOW");
    else if(!s.enabled) status=app_language_text("已连接 · 控制已锁定","Connected / control locked");
    else if(s.link.fault) status=app_language_text("运动不可用，已停车","Motion unavailable; parked");
    else status=app_language_text("伙伴就绪 · 手势控制","Together / gesture control ready");
    lv_label_set_text(s_status,status);
    char line[100];
    if(s.link.phase==3) snprintf(line,sizeof(line),app_language_is_english() ? "Code: %06lu" : "小暗号：%06lu",(unsigned long)s.link.code);
    else if(s.spinning) snprintf(line,sizeof(line),app_language_is_english() ? "Spin %.1f / %.1f s" : "转圈 %.1f / %.1f 秒",s.spin_elapsed_ms/1000.0,s.spin_duration_ms/1000.0);
    else {
        const char *zh[]={"宝仔：等你比个手势。","宝仔：向前出发！","宝仔：慢慢倒车。","宝仔：向左看看。","宝仔：向右看看。"};
        const char *en[]={"Bao: Show me a gesture.","Bao: Let's move forward!","Bao: Backing up gently.","Bao: Looking left.","Bao: Looking right."};
        snprintf(line,sizeof(line),"%s",app_language_text(zh[s.gesture<=4 ? s.gesture : 0],en[s.gesture<=4 ? s.gesture : 0]));
    }
    lv_label_set_text(s_action,line);
    const char *primary=s.link.phase==3 ? (s.link.confirmed ? app_language_text("等待对方确认","Waiting for confirmation") : app_language_text("确认配对","Confirm pairing")) :
        !s.link.bound ? app_language_text("寻找眼镜","Find glasses") : !s.link.connected ? app_language_text("自动找回伙伴中…","Reconnecting...") :
        s.enabled ? app_language_text("暂停手势控制","Pause control") : app_language_text("允许手势控制","Allow gesture control");
    lv_label_set_text(lv_obj_get_child(s_primary,0),primary);
    if(s_pixels && !s_popup) { glass_companion_avatar(s_pixels,&s,ms); lv_image_cache_drop(&s_descriptor); lv_obj_invalidate(s_image); }
    if(s_details) {
        char details[240]; snprintf(details,sizeof(details),"ESP-NOW / GlassLink\nhs=%u stop=%u bus=%lums\nTX=%lu RXdrop=%lu\nACK=%lu age=%lums",s.link.handshake,s.link.reason,(unsigned long)s.link.business_age,(unsigned long)s.link.tx_failed,(unsigned long)s.link.rx_dropped,(unsigned long)s.link.ack_seq,(unsigned long)s.link.ack_age);
        lv_label_set_text(s_details,details);
    }
}
