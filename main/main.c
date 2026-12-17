#include "eva_services.h"
#include "eva_paint.h"
#include "eva_adpcm.h"
#include "eva_logo_assets.h"
#include "bsp_display.h"
#include "bsp_i2c.h"
#include "bsp_battery.h"
#include "bsp_audio.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <string.h>
#include "esp_heap_caps.h"

typedef struct {
    bsp_btn_t key;
    bsp_btn_ev_t event;
} input_t;
static QueueHandle_t inputs;
static SemaphoreHandle_t ready;
static bool failed, pending_dma;
static unsigned frames, blocks, max_frame_us, timeouts;
static atomic_uint dropped;
static bool complete(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *event, void *ctx) {
    BaseType_t wake = pdFALSE;
    xSemaphoreGiveFromISR(ready, &wake);
    return wake == pdTRUE;
}
// 超时不伪造完成事件。回调迟到时，下一帧先收回传输所有权，再重画整屏。
static bool drain(void) {
    if (!pending_dma)
        return true;
    eva_page_t page = ui.page;
    unsigned changed = ui.changed;
    if (eva_mutex)
        eva_unlock();
    bool done = xSemaphoreTake(ready, pdMS_TO_TICKS(80)) == pdTRUE;
    if (eva_mutex)
        eva_lock();
    pending_dma = !done;
    if (!done && !(timeouts++ % 64))
        ESP_LOGW("eva", "LCD DMA timeout");
    return done && ui.page == page && ui.changed == changed;
}
static void submit(int y, const uint16_t *pixels) {
    uint16_t *p = (uint16_t *)pixels;
    for (int i = 0; i < 2400; i++)
        p[i] = __builtin_bswap16(p[i]);
    if (!drain()) {
        failed = true;
        eva_abort_present();
        return;
    }
    esp_err_t e = esp_lcd_panel_draw_bitmap(bsp_display_panel(), 0, y, 240, y + 10, p);
    if (e != ESP_OK) {
        failed = true;
        ESP_LOGE("eva", "LCD DMA: %d", e);
        eva_abort_present();
    } else {
        pending_dma = true;
        blocks++;
    }
}
static void paint(uint32_t mask, void (*draw)(void)) {
    int64_t start = esp_timer_get_time();
    failed = !drain();
    if (!failed)
        eva_present_mask(mask, draw, submit);
    if (!failed)
        failed = !drain();
    if (failed)
        eva_invalidate();
    unsigned us = esp_timer_get_time() - start;
    if (us > max_frame_us)
        max_frame_us = us;
    frames++;
}
static void report(void) {
    const unsigned caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    ESP_LOGI("eva",
             "heap free=%u min=%u largest=%u stack ui=%u worker=%u frames=%u max_us=%u tiles=%u "
             "timeouts=%u dropped=%u",
             (unsigned)heap_caps_get_free_size(caps), (unsigned)heap_caps_get_minimum_free_size(caps),
             (unsigned)heap_caps_get_largest_free_block(caps), (unsigned)uxTaskGetStackHighWaterMark(NULL),
             eva_worker_stack(), frames, max_frame_us, blocks, timeouts, atomic_exchange(&dropped, 0));
    frames = max_frame_us = blocks = timeouts = 0;
}
void eva_brightness(int p) { bsp_display_backlight(p); }
void eva_nerv(void) { eva_pixels(30, 70, 180, 180, eva_logo_nerv.data); }
static void key(bsp_btn_t k, bsp_btn_ev_t event, void *ctx) {
    input_t input = {k, event};
    if ((event == BSP_BTN_HOLD && uxQueueSpacesAvailable(inputs) < 5) ||
        xQueueSend(inputs, &input, 0) != pdTRUE)
        atomic_fetch_add(&dropped, 1);
}
#ifdef EVA_DEVICE_TEST
#include "../tests/online/device_keys.inc"
#endif
static void startup(void) {
    extern const uint8_t start[] asm("_binary_startup_adpcm_start");
    extern const uint8_t end[] asm("_binary_startup_adpcm_end");
    eva_adpcm_decoder_t decoder = {0};
    if (!eva_adpcm_reset(&decoder, start, end, 8000) || bsp_audio_init_playback() != ESP_OK ||
        bsp_audio_set_format(8000, 16, 1) != ESP_OK) {
        ESP_LOGW("eva", "startup sound unavailable");
    } else {
        bsp_audio_set_volume(ui.volume);
        int16_t pcm[256];
        while (!eva_adpcm_finished(&decoder)) {
            unsigned i = 0;
            while (i < 256 && !eva_adpcm_finished(&decoder))
                pcm[i++] = eva_adpcm_next(&decoder);
            if (bsp_audio_write(pcm, i * sizeof(*pcm)) != ESP_OK) {
                ESP_LOGW("eva", "startup write failed");
                break;
            }
        }
    }
    bsp_audio_deinit();
}
void app_main(void) {
    bsp_display_backlight_prepare();
    bsp_i2c_init();
    ESP_ERROR_CHECK(bsp_display_init());
    ready = xSemaphoreCreateBinary();
    inputs = xQueueCreate(24, sizeof(input_t));
    if (!ready || !inputs)
        return;
    esp_lcd_panel_io_callbacks_t callbacks = {.on_color_trans_done = complete};
    ESP_ERROR_CHECK(esp_lcd_panel_io_register_event_callbacks(bsp_display_io(), &callbacks, NULL));
    paint(UINT32_MAX, eva_nerv);
    eva_invalidate();
    eva_brightness(70);
    esp_err_t nvs = nvs_flash_init();
    esp_err_t data = nvs_flash_init_partition("eva_data");
    if (nvs != ESP_OK || data != ESP_OK)
        ESP_LOGE("eva", "NVS init %d data %d; no erase", nvs, data);
    bool battery = bsp_battery_init() == ESP_OK;
    eva_ui_init();
    eva_services_init();
    startup();
    // 避免 TLS 握手期间 UI 被优先级 3 的业务任务长时间推迟，仍低于音乐下载和解码。
    vTaskPrioritySet(NULL, 4);
    if (nvs != ESP_OK || data != ESP_OK)
        eva_notice("存储初始化失败", "请检查在线版分区表", HOME, NONE);
    ESP_ERROR_CHECK(bsp_button_init(key, NULL));
    ui.activity = esp_timer_get_time() / 1000;
    eva_brightness(ui.settings.brightness);
    unsigned poll = ui.activity - 30000, stats = ui.activity;
    for (;;) {
        input_t ev;
        bool pressed = xQueueReceive(inputs, &ev, pdMS_TO_TICKS(20)) == pdTRUE;
        unsigned now = esp_timer_get_time() / 1000;
        eva_lock();
        ui.now = now;
        if (pressed)
            eva_key(ev.key, ev.event);
        if (now - poll >= 30000) {
            poll = now;
            if (battery)
                ui.battery = bsp_battery_soc();
        }
        eva_tick(now);
        uint32_t mask = eva_dirty(pressed && ev.event != BSP_BTN_PRESS && ev.event != BSP_BTN_RELEASE);
        if (failed || mask)
            paint(mask, eva_draw);
#ifdef EVA_DEVICE_TEST
        device_test_poll();
#endif
        eva_unlock();
        if (now - stats >= 30000) {
            report();
            stats = now;
        }
    }
}
