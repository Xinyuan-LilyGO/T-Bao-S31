/*
 * SPDX-License-Identifier: Apache-2.0
 */
#include "app_memory.h"

#include "sdkconfig.h"
#if CONFIG_APP_MEMORY_DIAGNOSTICS_INTERVAL_SECONDS > 0 && CONFIG_SOC_TEMP_SENSOR_SUPPORTED
#include "driver/temperature_sensor.h"
static temperature_sensor_handle_t s_sensor;
#endif
#include "esp_clk_tree.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_memory_utils.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"

static const char *TAG = "APP_MEMORY";

#define APP_MEMORY_EVENT_UI_GAP       (1U << 0)
#define APP_MEMORY_EVENT_TOUCH        (1U << 1)
#define APP_MEMORY_EVENT_DISPATCH     (1U << 2)
#define APP_MEMORY_EVENT_LCD          (1U << 3)
#define APP_MEMORY_EVENT_CPU_FREQ     (1U << 4)

#define APP_MEMORY_UI_GAP_WARN_MS     150U
#define APP_MEMORY_TOUCH_WARN_MS      100U
#define APP_MEMORY_DISPATCH_WARN_MS   250U
#define APP_MEMORY_LCD_WARN_MS        100U

static void log_heap_region(const char *checkpoint, const char *region,
                            uint32_t caps)
{
    multi_heap_info_t info = {0};
    heap_caps_get_info(&info, caps);
    if ((caps & MALLOC_CAP_INTERNAL) != 0 &&
            info.largest_free_block < 2048) {
        ESP_LOGW(TAG, "%s %s: free=%u min=%u largest=%u B alloc_blocks=%u free_blocks=%u",
                 checkpoint, region, (unsigned)info.total_free_bytes,
                 (unsigned)info.minimum_free_bytes,
                 (unsigned)info.largest_free_block,
                 (unsigned)info.allocated_blocks, (unsigned)info.free_blocks);
    } else {
        ESP_LOGI(TAG, "%s %s: free=%u min=%u largest=%u B alloc_blocks=%u free_blocks=%u",
                 checkpoint, region, (unsigned)info.total_free_bytes,
                 (unsigned)info.minimum_free_bytes,
                 (unsigned)info.largest_free_block,
                 (unsigned)info.allocated_blocks, (unsigned)info.free_blocks);
    }
}

void app_memory_log_heap(const char *checkpoint)
{
    /* DMA 是内部堆的子集，不可把这两行的 free 相加作为总容量。 */
    log_heap_region(checkpoint, "internal",
                    MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    log_heap_region(checkpoint, "internal_dma",
                    MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    log_heap_region(checkpoint, "psram",
                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

void app_memory_log_event(const char *event)
{
    multi_heap_info_t internal = {0};
    multi_heap_info_t internal_dma = {0};
    multi_heap_info_t psram = {0};
    (void)heap_caps_get_info(&internal, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    (void)heap_caps_get_info(&internal_dma,
                             MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    (void)heap_caps_get_info(&psram, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    uint32_t hz = 0;
    int mhz = -1;
    if (esp_clk_tree_src_get_freq_hz(SOC_MOD_CLK_CPU,
                                     ESP_CLK_TREE_SRC_FREQ_PRECISION_APPROX,
                                     &hz) == ESP_OK && hz != 0) {
        mhz = (int)(hz / 1000000U);
    }
    int chip_c = -1;
#if CONFIG_APP_MEMORY_DIAGNOSTICS_INTERVAL_SECONDS > 0 && CONFIG_SOC_TEMP_SENSOR_SUPPORTED
    float celsius;
    if (s_sensor != NULL && temperature_sensor_get_celsius(s_sensor, &celsius) == ESP_OK) {
        chip_c = (int)(celsius + 0.5f);
    }
#endif
    ESP_LOGW(TAG,
             "EVENT=%s uptime_s=%u cpu_mhz=%d chip_c=%d "
             "internal_free=%u internal_largest=%u internal_dma_free=%u "
             "internal_dma_largest=%u psram_free=%u psram_largest=%u",
             event != NULL ? event : "unknown",
             (unsigned)(esp_timer_get_time() / 1000000), mhz, chip_c,
             (unsigned)internal.total_free_bytes,
             (unsigned)internal.largest_free_block,
             (unsigned)internal_dma.total_free_bytes,
             (unsigned)internal_dma.largest_free_block,
             (unsigned)psram.total_free_bytes,
             (unsigned)psram.largest_free_block);
}

#if CONFIG_APP_MEMORY_DIAGNOSTICS_INTERVAL_SECONDS > 0
/* 50 ms 的页面 tick 在表情、视频和静态页也运行；不能用没有重绘来判定卡死。
 * 只在短临界区更新/复制数字和静态页名，不在其中查堆、访问传感器或打印。 */
typedef struct {
    const char *page;
    int64_t tick_us;
    int64_t lcd_start_us;
    int64_t lvgl_us;
    int64_t touch_us;
    bool lvgl_paused;
    unsigned lvgl_gap_max_ms;
    unsigned touch_count;
    unsigned touch_max_ms;
    unsigned touch_missed;
    unsigned gestures;
    unsigned dispatch_max_ms;
    unsigned gap_max_ms;
    unsigned lock_timeouts;
    unsigned lvgl_reads;
    unsigned lcd_count;
    unsigned lcd_max_ms;
    unsigned lvgl_frames;
    unsigned frame_max_ms;
    unsigned frame_over_33ms;
    bool ui_gap_warned;
    bool touch_warned;
    bool dispatch_warned;
    bool lcd_warned;
} ui_stats_t;

static portMUX_TYPE s_stats_lock = portMUX_INITIALIZER_UNLOCKED;
static ui_stats_t s_ui;
static int64_t s_last_sample_us;

/* 仅 lifecycle worker 使用，不与 UI 共用锁。-1 表示当前或整个窗口无有效值。 */
typedef struct {
    int mhz, min_mhz, max_mhz;
    int chip_c, peak_c;
    unsigned samples;
} clock_window_t;

static clock_window_t s_clock;
static uint32_t s_event_pending;
static bool s_cpu_freq_warned;

static void mark_event_locked(uint32_t event)
{
    s_event_pending |= event;
}

static void mark_event(uint32_t event)
{
    portENTER_CRITICAL(&s_stats_lock);
    mark_event_locked(event);
    portEXIT_CRITICAL(&s_stats_lock);
}

static void drain_event_logs(void)
{
    uint32_t pending;
    portENTER_CRITICAL(&s_stats_lock);
    pending = s_event_pending;
    s_event_pending = 0;
    portEXIT_CRITICAL(&s_stats_lock);

    if (pending & APP_MEMORY_EVENT_UI_GAP) app_memory_log_event("ui_gap_over_150ms");
    if (pending & APP_MEMORY_EVENT_TOUCH) app_memory_log_event("touch_over_100ms");
    if (pending & APP_MEMORY_EVENT_DISPATCH) app_memory_log_event("gesture_dispatch_over_250ms");
    if (pending & APP_MEMORY_EVENT_LCD) app_memory_log_event("lcd_flush_over_100ms");
    if (pending & APP_MEMORY_EVENT_CPU_FREQ) app_memory_log_event("cpu_frequency_below_configured");
}

static void reset_clock_window(void)
{
    s_clock = (clock_window_t){ .mhz = -1, .min_mhz = -1, .max_mhz = -1,
                               .chip_c = -1, .peak_c = -1 };
}

/* 持有 s_stats_lock 时调用；跨窗口保留未完成的按下、刷新和轮询时间。 */
static void reset_ui_window(void)
{
    s_ui.gap_max_ms = s_ui.lock_timeouts = 0;
    s_ui.lvgl_reads = s_ui.lvgl_gap_max_ms = 0;
    s_ui.touch_count = s_ui.touch_max_ms = s_ui.touch_missed = 0;
    s_ui.gestures = s_ui.dispatch_max_ms = 0;
    s_ui.lcd_count = s_ui.lcd_max_ms = 0;
    s_ui.lvgl_frames = s_ui.frame_max_ms = s_ui.frame_over_33ms = 0;
    s_ui.ui_gap_warned = false;
}

#if !CONFIG_FREERTOS_SMP && configGENERATE_RUN_TIME_STATS && \
    INCLUDE_xTaskGetIdleTaskHandle && CONFIG_FREERTOS_RUN_TIME_STATS_USING_ESP_TIMER
static int cpu_busy_percent(BaseType_t core, int64_t elapsed_us)
{
    static configRUN_TIME_COUNTER_TYPE previous[configNUMBER_OF_CORES];
    if (core >= configNUMBER_OF_CORES) {
        return -1;
    }
    const configRUN_TIME_COUNTER_TYPE idle = ulTaskGetIdleRunTimeCounterForCore(core);
    /* 保持无符号计数器的位宽再做差，跨 32 位微秒计数回绕仍可采样。 */
    const configRUN_TIME_COUNTER_TYPE delta = idle - previous[core];
    previous[core] = idle;
    if (elapsed_us <= 0 || elapsed_us > UINT32_MAX) {
        return -1;
    }
    const uint64_t idle_pct = ((uint64_t)delta * 100 + elapsed_us / 2) / elapsed_us;
    return idle_pct >= 100 ? 0 : 100 - (int)idle_pct;
}
#else
static int cpu_busy_percent(BaseType_t core, int64_t elapsed_us)
{
    (void)core;
    (void)elapsed_us;
    return -1;
}
#endif
#endif

void app_memory_diagnostics_init(void)
{
#if CONFIG_APP_MEMORY_DIAGNOSTICS_INTERVAL_SECONDS > 0
#if CONFIG_SOC_TEMP_SENSOR_SUPPORTED
    /* 驱动一次性安装，失败不影响启动，也不在内存紧张时反复重试。 */
    const temperature_sensor_config_t config = TEMPERATURE_SENSOR_CONFIG_DEFAULT(20, 100);
    esp_err_t ret = temperature_sensor_install(&config, &s_sensor);
    if (ret == ESP_OK) {
        ret = temperature_sensor_enable(s_sensor);
        if (ret != ESP_OK) {
            temperature_sensor_uninstall(s_sensor);
            s_sensor = NULL;
        }
    }
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "chip temperature unavailable: %s", esp_err_to_name(ret));
    }
#endif
    reset_clock_window();
    (void)cpu_busy_percent(0, 0);
    (void)cpu_busy_percent(1, 0);
    portENTER_CRITICAL(&s_stats_lock);
    s_last_sample_us = esp_timer_get_time();
    s_ui.tick_us = s_last_sample_us;
    s_ui.lvgl_us = s_ui.lvgl_paused ? 0 : s_last_sample_us;
    reset_ui_window();
    portEXIT_CRITICAL(&s_stats_lock);
#endif
}

void app_memory_sample_clock(void)
{
#if CONFIG_APP_MEMORY_DIAGNOSTICS_INTERVAL_SECONDS > 0
    /* 读取 S31 CPU 时钟树，而不是配置文件中的默认频率。失败样本不参与极值。 */
    uint32_t hz = 0;
    s_clock.mhz = -1;
    if (esp_clk_tree_src_get_freq_hz(SOC_MOD_CLK_CPU, ESP_CLK_TREE_SRC_FREQ_PRECISION_EXACT,
                                     &hz) == ESP_OK && hz != 0) {
        const int mhz = (int)(hz / 1000000U);
        s_clock.mhz = mhz;
        if (s_clock.min_mhz < 0 || mhz < s_clock.min_mhz) s_clock.min_mhz = mhz;
        if (mhz > s_clock.max_mhz) s_clock.max_mhz = mhz;
        if (mhz < CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ) {
            if (!s_cpu_freq_warned) {
                s_cpu_freq_warned = true;
                mark_event(APP_MEMORY_EVENT_CPU_FREQ);
            }
        } else {
            s_cpu_freq_warned = false;
        }
        ++s_clock.samples;
    }
    s_clock.chip_c = -1;
#if CONFIG_SOC_TEMP_SENSOR_SUPPORTED
    float celsius;
    if (s_sensor && temperature_sensor_get_celsius(s_sensor, &celsius) == ESP_OK) {
        s_clock.chip_c = (int)(celsius + 0.5f);
        if (s_clock.chip_c > s_clock.peak_c) s_clock.peak_c = s_clock.chip_c;
    }
#endif
    drain_event_logs();
#endif
}

void app_memory_ui_tick(const char *page)
{
#if CONFIG_APP_MEMORY_DIAGNOSTICS_INTERVAL_SECONDS > 0
    portENTER_CRITICAL(&s_stats_lock);
    if (page == NULL) {
        ++s_ui.lock_timeouts;
    } else {
        const int64_t now = esp_timer_get_time();
        const unsigned gap_ms = (unsigned)((now - s_ui.tick_us) / 1000);
        if (gap_ms > s_ui.gap_max_ms) s_ui.gap_max_ms = gap_ms;
        if (gap_ms > APP_MEMORY_UI_GAP_WARN_MS && !s_ui.ui_gap_warned) {
            s_ui.ui_gap_warned = true;
            mark_event_locked(APP_MEMORY_EVENT_UI_GAP);
        } else if (gap_ms <= APP_MEMORY_UI_GAP_WARN_MS) {
            s_ui.ui_gap_warned = false;
        }
        s_ui.tick_us = now;
        s_ui.page = page;
    }
    portEXIT_CRITICAL(&s_stats_lock);
#else
    (void)page;
#endif
}

void app_memory_lvgl_active(bool active)
{
#if CONFIG_APP_MEMORY_DIAGNOSTICS_INTERVAL_SECONDS > 0
    portENTER_CRITICAL(&s_stats_lock);
    /* 表情和直绘视频故意停止 LVGL，不能把这段时间计为卡顿。 */
    if (s_ui.lvgl_paused != !active) {
        s_ui.lvgl_paused = !active;
        s_ui.lvgl_us = active ? esp_timer_get_time() : 0;
        s_ui.touch_us = 0;
    }
    portEXIT_CRITICAL(&s_stats_lock);
#else
    (void)active;
#endif
}

void app_memory_touch_contact(bool down)
{
#if CONFIG_APP_MEMORY_DIAGNOSTICS_INTERVAL_SECONDS > 0
    portENTER_CRITICAL(&s_stats_lock);
    if (!down && s_ui.touch_us) {
        ++s_ui.touch_missed;  /* 松开前 LVGL 没有读到本次按下。 */
    }
    if (down) {
        s_ui.touch_warned = false;
        s_ui.dispatch_warned = false;
    }
    s_ui.touch_us = down && !s_ui.lvgl_paused ? esp_timer_get_time() : 0;
    portEXIT_CRITICAL(&s_stats_lock);
#else
    (void)down;
#endif
}

void app_memory_lvgl_read(bool pressed)
{
#if CONFIG_APP_MEMORY_DIAGNOSTICS_INTERVAL_SECONDS > 0
    portENTER_CRITICAL(&s_stats_lock);
    if (!s_ui.lvgl_paused) {
        const int64_t now = esp_timer_get_time();
        if (s_ui.lvgl_us) {
            const unsigned gap = (unsigned)((now - s_ui.lvgl_us) / 1000);
            if (gap > s_ui.lvgl_gap_max_ms) s_ui.lvgl_gap_max_ms = gap;
        }
        s_ui.lvgl_us = now;
        ++s_ui.lvgl_reads;
        if (pressed && s_ui.touch_us) {
            const unsigned ms = (unsigned)((now - s_ui.touch_us) / 1000);
            if (ms > s_ui.touch_max_ms) s_ui.touch_max_ms = ms;
            if (ms > APP_MEMORY_TOUCH_WARN_MS && !s_ui.touch_warned) {
                s_ui.touch_warned = true;
                mark_event_locked(APP_MEMORY_EVENT_TOUCH);
            }
            ++s_ui.touch_count;
            s_ui.touch_us = 0;
        }
    }
    portEXIT_CRITICAL(&s_stats_lock);
#else
    (void)pressed;
#endif
}

void app_memory_gesture_dispatch(uint32_t last_touch_ms)
{
#if CONFIG_APP_MEMORY_DIAGNOSTICS_INTERVAL_SECONDS > 0
    /* 包含松手消抖和排队时间，不包含用户按住的时间；表情主页也可用。 */
    const uint32_t delay = (uint32_t)(esp_timer_get_time() / 1000) - last_touch_ms;
    portENTER_CRITICAL(&s_stats_lock);
    if (delay > s_ui.dispatch_max_ms) s_ui.dispatch_max_ms = delay;
    if (delay > APP_MEMORY_DISPATCH_WARN_MS && !s_ui.dispatch_warned) {
        s_ui.dispatch_warned = true;
        mark_event_locked(APP_MEMORY_EVENT_DISPATCH);
    }
    ++s_ui.gestures;
    portEXIT_CRITICAL(&s_stats_lock);
#else
    (void)last_touch_ms;
#endif
}

#if CONFIG_APP_MEMORY_DIAGNOSTICS_INTERVAL_SECONDS > 0
/* Caller holds s_stats_lock. Each DMA contributes one flush; only the
 * final rectangle of a rendered frame contributes one LVGL frame. */
static void lcd_finish_locked(int64_t now, int64_t frame_start_us)
{
    const unsigned ms = (unsigned)((now - s_ui.lcd_start_us) / 1000);
    if (ms > s_ui.lcd_max_ms) s_ui.lcd_max_ms = ms;
    if (ms > APP_MEMORY_LCD_WARN_MS && !s_ui.lcd_warned) {
        s_ui.lcd_warned = true;
        mark_event_locked(APP_MEMORY_EVENT_LCD);
    } else if (ms <= APP_MEMORY_LCD_WARN_MS) {
        s_ui.lcd_warned = false;
    }
    ++s_ui.lcd_count;
    s_ui.lcd_start_us = 0;
    if (frame_start_us > 0) {
        const int64_t elapsed = now - frame_start_us;
        const unsigned frame_ms = (unsigned)(elapsed / 1000);
        ++s_ui.lvgl_frames;
        if (elapsed > 33000) ++s_ui.frame_over_33ms;
        if (frame_ms > s_ui.frame_max_ms) s_ui.frame_max_ms = frame_ms;
    }
}
#endif

void app_memory_lvgl_done_isr(int64_t frame_start_us)
{
#if CONFIG_APP_MEMORY_DIAGNOSTICS_INTERVAL_SECONDS > 0
    portENTER_CRITICAL_ISR(&s_stats_lock);
    lcd_finish_locked(esp_timer_get_time(), frame_start_us);
    portEXIT_CRITICAL_ISR(&s_stats_lock);
#else
    (void)frame_start_us;
#endif
}

void app_memory_lcd_flush(bool starting)
{
#if CONFIG_APP_MEMORY_DIAGNOSTICS_INTERVAL_SECONDS > 0
    portENTER_CRITICAL(&s_stats_lock);
    if (starting) {
        s_ui.lcd_start_us = esp_timer_get_time();
    } else {
        lcd_finish_locked(esp_timer_get_time(), 0);
    }
    portEXIT_CRITICAL(&s_stats_lock);
#else
    (void)starting;
#endif
}

void app_memory_log_runtime(void)
{
#if CONFIG_APP_MEMORY_DIAGNOSTICS_INTERVAL_SECONDS > 0
    portENTER_CRITICAL(&s_stats_lock);
    const int64_t now = esp_timer_get_time();
    const ui_stats_t ui = s_ui;
    /* 不清除最后成功时间或仍在进行的传输，连续卡住时 age 会逐次增加。 */
    reset_ui_window();
    portEXIT_CRITICAL(&s_stats_lock);

    const int64_t elapsed = now - s_last_sample_us;
    s_last_sample_us = now;
    const int cpu0 = cpu_busy_percent(0, elapsed);
    const int cpu1 = cpu_busy_percent(1, elapsed);
    ESP_LOGI(TAG, "periodic uptime_s=%u window_ms=%u tasks=%u cpu0=%d%% cpu1=%d%% "
             "chip_c=%d chip_peak_c=%d cpu_mhz=%d cpu_min_mhz=%d cpu_max_mhz=%d freq_samples=%u",
             (unsigned)(now / 1000000), (unsigned)(elapsed / 1000),
             (unsigned)uxTaskGetNumberOfTasks(), cpu0, cpu1, s_clock.chip_c, s_clock.peak_c,
             s_clock.mhz, s_clock.min_mhz, s_clock.max_mhz, s_clock.samples);
    reset_clock_window();
    const unsigned lvgl_age = ui.lvgl_us ? (unsigned)((now - ui.lvgl_us) / 1000) : 0;
    ESP_LOGI(TAG, "periodic lvgl_active=%u lvgl_age_ms=%u lvgl_gap_max_ms=%u "
             "touch_count=%u touch_max_ms=%u touch_missed=%u gestures=%u dispatch_max_ms=%u",
             (unsigned)!ui.lvgl_paused, lvgl_age, ui.lvgl_gap_max_ms, ui.touch_count,
             ui.touch_max_ms, ui.touch_missed, ui.gestures, ui.dispatch_max_ms);
    const unsigned fps10 = elapsed > 0 ? (unsigned)((uint64_t)ui.lvgl_frames * 10000000ULL / elapsed) : 0;
    ESP_LOGI(TAG, "periodic lvgl_frames=%u lvgl_fps=%u.%u frame_max_ms=%u frame_over_33ms=%u",
             ui.lvgl_frames, fps10 / 10, fps10 % 10, ui.frame_max_ms, ui.frame_over_33ms);
    const unsigned age = (unsigned)((now - ui.tick_us) / 1000);
    const unsigned pending = ui.lcd_start_us ? (unsigned)((now - ui.lcd_start_us) / 1000) : 0;
    const unsigned slow_ms = 250;  /* 5 个正常的页面 tick；仅用于标记，不触发重启。 */
    const bool slow = age >= slow_ms || ui.gap_max_ms >= slow_ms || ui.lock_timeouts ||
                      lvgl_age >= slow_ms || ui.lvgl_gap_max_ms >= slow_ms ||
                      ui.touch_max_ms >= slow_ms || ui.dispatch_max_ms >= slow_ms ||
                      pending >= slow_ms || ui.lcd_max_ms >= slow_ms;
    ESP_LOGI(TAG, "periodic page=%s ui_age_ms=%u ui_gap_max_ms=%u lock_timeouts=%u "
             "lvgl_reads=%u lcd_flushes=%u lcd_max_ms=%u lcd_pending_ms=%u%s",
             ui.page ? ui.page : "unknown", age, ui.gap_max_ms, ui.lock_timeouts,
             ui.lvgl_reads, ui.lcd_count, ui.lcd_max_ms, pending, slow ? " UI_SLOW" : "");
#endif
}

void app_memory_log_current_task(const char *checkpoint)
{
#if INCLUDE_uxTaskGetStackHighWaterMark == 1
    /* 不保留其他任务的 handle/name，也不暂停全系统来扫描全部栈。
     * ESP-IDF 返回字节数，不乘 sizeof(StackType_t)。 */
    const unsigned free_min = (unsigned)uxTaskGetStackHighWaterMark(NULL);
    const char *region = esp_ptr_external_ram(xTaskGetStackStart(NULL))
        ? "psram" : "internal";
    if (free_min < 768) {
        ESP_LOGW(TAG, "%s task=%s stack=%s stack_free_min=%u B",
                 checkpoint, pcTaskGetName(NULL), region, free_min);
    } else {
        ESP_LOGI(TAG, "%s task=%s stack=%s stack_free_min=%u B",
                 checkpoint, pcTaskGetName(NULL), region, free_min);
    }
#else
    (void)checkpoint;
#endif
}

void app_memory_log_current_task_periodic(const char *checkpoint,
                                         int64_t *last_sample_us)
{
#if CONFIG_APP_MEMORY_DIAGNOSTICS_INTERVAL_SECONDS > 0
    const int64_t now = esp_timer_get_time();
    const int64_t interval_us =
        (int64_t)CONFIG_APP_MEMORY_DIAGNOSTICS_INTERVAL_SECONDS * 1000000;
    if (*last_sample_us != 0 && now - *last_sample_us < interval_us) {
        return;
    }
    *last_sample_us = now == 0 ? 1 : now;
    app_memory_log_current_task(checkpoint);
#else
    (void)checkpoint;
    (void)last_sample_us;
#endif
}
