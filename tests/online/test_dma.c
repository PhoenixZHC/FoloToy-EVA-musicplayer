/* 使用固件的提交和等待函数，模拟延迟回调及驱动拒收。 */
#include "eva_paint.h"
#include "eva_online.h"
#include <stdatomic.h>
#include <assert.h>
#include <stdio.h>
typedef int esp_err_t, BaseType_t;
typedef void *esp_lcd_panel_io_handle_t, *esp_lcd_panel_io_event_data_t;
#define ESP_OK 0
#define ESP_LOGW(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
#define pdFALSE 0
#define pdTRUE 1
#define pdMS_TO_TICKS(n) (n)
eva_ui_t ui;
static bool eva_mutex = true, locked = true, late, refuse;
static int ready;
static const uint16_t *inflight;
static unsigned submits;
static void eva_lock(void) {
    assert(!locked);
    locked = true;
}
static void eva_unlock(void) {
    assert(locked);
    locked = false;
}
static int esp_timer_get_time(void) { return 1; }
static int bsp_display_panel(void) { return 0; }
#define xSemaphoreGiveFromISR(sem, wake)                                                                   \
    do {                                                                                                   \
        assert(!(sem));                                                                                    \
        (sem) = 1;                                                                                         \
    } while (0)
static bool take(int ticks) {
    assert(!locked && ticks == 80);
    if (!ready)
        return false;
    ready = 0;
    inflight = NULL;
    return true;
}
#define xSemaphoreTake(sem, ticks) take(ticks)
static int esp_lcd_panel_draw_bitmap(int panel, int x, int y, int w, int bottom, const uint16_t *p) {
    assert(locked && !inflight && bottom == y + 10);
    if (refuse)
        return -1;
    submits++;
    inflight = p;
    if (!late)
        ready = 1;
    return ESP_OK;
}
#include "dma.inc"
static void draw(void) { eva_fill(0, 0, 240, 320, 0x1234); }
int main(void) {
    (void)dropped;
    late = true;
    paint(UINT32_MAX, draw);
    assert(failed && locked && submits == 1 && timeouts == 1 && pending_dma && *inflight == 0x3412);
    paint(0, draw);
    assert(submits == 1 && *inflight == 0x3412);
    complete(NULL, NULL, NULL);
    late = false;
    paint(0, draw);
    assert(!failed && !pending_dma && submits == 33 && locked);
    eva_invalidate();
    refuse = true;
    paint(UINT32_MAX, draw);
    assert(failed && !pending_dma && !ready);
    refuse = false;
    paint(0, draw);
    assert(!failed && submits == 65);
}
