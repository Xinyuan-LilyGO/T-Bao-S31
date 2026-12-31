"""S31 full-frame contract and host execution of the LVGL flush callbacks."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
DISPLAY = (ROOT / 'main/esp_xiaozhi_chat_display.c').read_text(encoding='utf-8')


def function(signature):
    start = DISPLAY.index(signature)
    return DISPLAY[start:DISPLAY.index('\n}', start) + 2]


class DisplayPipeline(unittest.TestCase):
    def test_full_rendering_and_fixed_panel_orientation(self):
        self.assertIn('.buffer_size = (uint32_t)(width * height)', DISPLAY)
        self.assertIn('.full_refresh = 1', DISPLAY)
        self.assertIn('.direct_mode = 0', DISPLAY)
        self.assertIn('.double_buffer = true', DISPLAY)
        self.assertIn('.sw_rotate = TBAO_LCD_SW_ROTATE', DISPLAY)
        self.assertRegex(DISPLAY, r'#if CONFIG_ESP_BOARD_TBAO_S31_BOARD\s+'
                                  r'#define TBAO_LCD_SW_ROTATE\s+1')
        self.assertNotIn('.rounder_cb', DISPLAY)
        self.assertIn('lcd_refresh_ready_cb, LV_EVENT_REFR_READY', DISPLAY)
        self.assertIn('.max_transfer_bytes = 204800', (ROOT / 'components/gen_bmgr_codes/'
                      'gen_board_device_config.c').read_text(encoding='utf-8'))

    def test_dma_is_fenced_before_unlock(self):
        flush = function('static void lcd_display_flush_cb(')
        self.assertNotIn('lv_draw_sw_rgb565_swap', flush)
        self.assertNotIn('esp_lcd_panel_draw_bitmap', flush)
        self.assertNotIn('xSemaphoreGive', flush)
        end = function('static esp_err_t panel_end_flush(')
        self.assertLess(end.index('panel_drain_locked()'), end.index('xSemaphoreGive'))
        drain = function('static esp_err_t panel_drain_locked(')
        self.assertLess(drain.index('if (ret == ESP_OK)'), drain.index('panel_notify_flush_finished'))
        done = function('static bool emote_on_flush_done(const esp_lcd_panel_io_handle_t')
        self.assertIn('switch (owner)', done)
        self.assertLess(done.index('app_memory_lvgl_done_isr'), done.index('lv_display_flush_ready'))

    def test_frame_recovery_on_host(self):
        compiler = shutil.which('cl') or shutil.which('cc')
        if not compiler:
            self.skipTest('requires MSVC developer prompt or a host cc')
        program = r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
typedef struct { int x1, y1, x2, y2; } lv_area_t;
typedef struct { int flushing, last; } lv_display_t;
typedef struct {
    struct { lv_display_t *lv_disp; } base;
    void (*port_flush_cb)(lv_display_t *, const lv_area_t *, uint8_t *);
    bool redraw_pending, redraw_retried;
    int64_t render_start_us, tx_frame_start_us;
} lcd_display_t;
typedef lcd_display_t lv_event_t;
typedef int esp_err_t;
typedef unsigned TickType_t;
#define ESP_OK 0
#define ESP_ERR_TIMEOUT 1
#define ESP_LOGE(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
#define LVGL_FLUSH_WAIT_TIMEOUT_MS 100
#define pdMS_TO_TICKS(ms) (ms)
#define xTaskGetTickCount() ticks
#define vTaskDelay(t) (ticks += (t))
#define lv_display_get_horizontal_resolution(d) 320
#define lv_display_get_vertical_resolution(d) 320
#define lv_display_flush_is_last(d) ((d)->last)
#define lv_display_flush_ready(d) ((d)->flushing = 0)
#define lv_event_get_user_data(e) (e)
#define lv_display_get_screen_active(d) (d)
#define lv_obj_invalidate(obj) (++redraws)
#define panel_begin_flush(owner) begin_status
#define panel_end_flush(owner, status) finish()
#ifdef _MSC_VER
#define __atomic_store_n(p,val,order) (*(p) = (val))
#define __atomic_exchange_n(p,val,order) exchange(p,val)
static bool exchange(bool *p, bool v) { bool old = *p; *p = v; return old; }
#endif
static lcd_display_t lcd, *s_panel_lcd = &lcd;
static lv_display_t display;
static unsigned ticks;
static int begin_status, draws, drains, redraws, retries;
static void draw(lv_display_t *d, const lv_area_t *a, uint8_t *buf) {
    assert(d->flushing && d->last && a->x2 == 319 && a->y2 == 319);
    assert(draws == drains);
    ++draws;
}
static int finish(void) {
    assert(draws == drains + 1);
    ++drains;
    lv_display_flush_ready(&display);
    return ESP_OK;
}
static int panel_wait_for_flush_idle(void) {
    assert(display.flushing && ticks >= 100);
    return ++retries == 1 ? -1 : ESP_OK;
}
''' + '\n'.join(function('static void ' + name + '(') for name in (
            'lcd_display_flush_cb', 'lcd_refresh_ready_cb', 'lvgl_port_flush_wait_cb')) + r'''
static void refresh(lv_area_t area, int last) {
    display.flushing = 1;
    display.last = last;
    lcd_display_flush_cb(&display, &area, NULL);
    assert(!display.flushing);
    lcd_refresh_ready_cb(&lcd);
}
int main(void) {
    lcd.base.lv_disp = &display;
    lcd.port_flush_cb = draw;
    lv_area_t full = {0, 0, 319, 319}, patch = {8, 16, 239, 63};
    refresh(patch, 1);                 /* no isolated patch on the panel */
    assert(!draws && redraws == 1);
    refresh(full, 0);                  /* repeated failure: bounded retry */
    assert(!draws && redraws == 1);
    for (int i = 0; i < 100; ++i) refresh(full, 1);
    assert(draws == 100 && drains == 100 && redraws == 1);
    begin_status = ESP_ERR_TIMEOUT;    /* final drag frame missed */
    refresh(full, 1);
    assert(draws == 100 && redraws == 2);
    begin_status = 2;                  /* face/video owns the panel */
    refresh(full, 1);
    assert(draws == 100 && redraws == 2);
    display.flushing = 1;
    lvgl_port_flush_wait_cb(&display);
    assert(!display.flushing && retries == 2);
    return 0;
}
'''
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / 'display.c'
            source.write_text(program, encoding='utf-8')
            exe = Path(folder) / 'display.exe'
            if Path(compiler).stem.lower() == 'cl':
                flags = ['/nologo', '/std:c11', '/Fe:display.exe']
            else:
                flags = ['-std=c11', '-o', str(exe)]
            subprocess.run([compiler, *flags, source.name], cwd=folder, check=True)
            subprocess.run([str(exe)], cwd=folder, check=True, timeout=5)
