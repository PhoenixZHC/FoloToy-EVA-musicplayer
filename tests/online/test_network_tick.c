#include <assert.h>
#include <time.h>
#include "eva_online.h"
eva_ui_t ui;
typedef int esp_err_t;
enum { ESP_OK, ESP_ERR_WIFI_CONN, WIFI_PS_NONE, WIFI_PS_MIN_MODEM, SNTP_OPMODE_POLL };
#define ESP_LOGW(...) ((void)0)
#define esp_sntp_setoperatingmode(mode) ((void)0)
#define esp_sntp_setservername(id, host) ((void)0)
#define esp_sntp_init() ((void)0)
static bool up, low_latency, scanning, auto_join, time_started, ap_open, ap_ready, busy;
static int64_t reconnect_at;
static unsigned power_retry, attempts, connects, calls;
static int ps;
static bool fail;
static int64_t esp_timer_get_time(void) { return (int64_t)ui.now * 1000; }
static int esp_wifi_connect(void) {
    connects++;
    return ESP_OK;
}
static int esp_wifi_set_ps(int value) {
    calls++;
    ps = value;
    return fail ? -1 : ESP_OK;
}
bool eva_job_active(void) { return busy; }
bool eva_job(eva_action_t action) {
    assert(!busy && ui.retry == action);
    busy = true;
    return true;
}
void eva_goto(eva_page_t page, int focus) { ui.page = page; }
#include "network.inc"
int main(void) {
    up = true;
    auto_join = true;
    ui.playing = true;
    fail = true;
    eva_network_tick();
    assert(calls == 1 && !low_latency);
    fail = false;
    ui.now = 100;
    eva_network_tick();
    assert(calls == 1);
    ui.now = 2000;
    eva_network_tick();
    assert(low_latency && ps == WIFI_PS_NONE);
    ui.paused = true;
    eva_network_tick();
    assert(!low_latency && ps == WIFI_PS_MIN_MODEM);
    busy = true;
    eva_network_tick();
    assert(low_latency && ps == WIFI_PS_NONE);
    busy = false;
    eva_network_tick();
    assert(!low_latency && ps == WIFI_PS_MIN_MODEM);
    ui.switching = true;
    eva_network_tick();
    assert(low_latency);
    up = false;
    busy = true;
    eva_network_tick();
    assert(connects == 1);
    ui.now += 3000;
    scanning = true;
    eva_network_tick();
    assert(connects == 1);
    scanning = false;
    eva_network_tick();
    assert(connects == 2);
    busy = false;
    ap_open = true;
    ui.page = HOTSPOT;
    ui.changed = ui.now;
    ui.now += 300001;
    eva_network_tick();
    assert(ui.retry == AP_CLOSE && ui.page == WAITING && connects == 2);
    busy = false;
    ui.page = HOTSPOT;
    ap_ready = true;
    eva_network_tick();
    assert(ui.retry == JOIN);
    busy = false;
    ui.page = NETWORK;
    eva_network_tick();
    assert(ui.retry == AP_CLOSE);
}
