#include "eva_services.h"
#include "eva_settings_store.h"
#include "eva_radio_player.h"
#include "audio_stream.h"
#include "bounded_http.h"
#include "netease_direct_client.h"
#include "nvs.h"
#include "esp_log.h"
#include "esp_app_desc.h"
#include "esp_http_client.h"
#include "esp_timer.h"
#include "freertos/task.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
SemaphoreHandle_t eva_mutex;
atomic_bool cancelled;
static bool active;
static eva_action_t operation;
static TaskHandle_t worker;
extern int netease_last_http(void);
extern int qqmusic_last_http(void);

unsigned eva_worker_stack(void) { return worker ? uxTaskGetStackHighWaterMark(worker) : 0; }
void eva_lock(void) { xSemaphoreTake(eva_mutex, portMAX_DELAY); }
void eva_unlock(void) { xSemaphoreGive(eva_mutex); }
const char *eva_version(void) { return esp_app_get_description()->version; }
void eva_clock_text(char *s, int cap) {
    time_t t = time(NULL);
    struct tm local;
    if (t > 1700000000 && localtime_r(&t, &local))
        strftime(s, cap, "%H:%M", &local);
}
esp_err_t eva_put(const char *key, const void *data, size_t size) {
    nvs_handle_t n;
    esp_err_t e = nvs_open_from_partition("eva_data", "online", NVS_READWRITE, &n);
    if (e != ESP_OK)
        return e;
    e = nvs_set_blob(n, key, data, size);
    if (e == ESP_OK)
        e = nvs_commit(n);
    nvs_close(n);
    return e;
}
esp_err_t eva_read(const char *key, void *data, size_t size) {
    nvs_handle_t n;
    esp_err_t e = nvs_open_from_partition("eva_data", "online", NVS_READONLY, &n);
    if (e != ESP_OK)
        return e;
    size_t actual = size;
    e = nvs_get_blob(n, key, data, &actual);
    nvs_close(n);
    if (e != ESP_OK && e != ESP_ERR_NVS_NOT_FOUND)
        ESP_LOGW("eva", "read %s: %d", key, e);
    return e == ESP_OK && actual != size ? ESP_ERR_INVALID_SIZE : e;
}
bool eva_get(const char *key, void *data, size_t size) { return eva_read(key, data, size) == ESP_OK; }
bool eva_store(void) {
    uint8_t pref[] = {ui.home, ui.volume};
    bool settings_ok = eva_settings_save(&ui.settings) == ESP_OK;
    bool pref_ok = eva_put("preferences", pref, sizeof(pref)) == ESP_OK;
    return settings_ok && pref_ok;
}
void eva_change_volume(void) {
    if (ui.radio)
        eva_radio_player_volume(ui.volume);
    else
        audio_stream_set_volume(ui.volume);
}
static const char *reason(eva_action_t a, esp_err_t e, char *info) {
    if (e == ESP_ERR_NO_MEM)
        return "内存不足，请稍后重试";
    if (e == ESP_ERR_TIMEOUT && a == STOP)
        return "音频仍在释放，请重试";
    if (a == CHECK && !eva_connected())
        return "Wi-Fi 未连接";
    if (!ui.clock_ready && (a <= PREVIOUS || a == LOOKUP || a == REPAIR) && eva_connected() &&
        (e == ESP_ERR_HTTP_CONNECT || e == ESP_ERR_TIMEOUT))
        return "时间未同步，请稍后重试";
    if (a == JOIN && e == ESP_ERR_INVALID_ARG)
        return "请检查无线密码";
    if (a == JOIN && e == ESP_ERR_TIMEOUT)
        return "连接超时，请检查密码";
    if (e == EVA_QUEUE_LIMIT)
        return "歌单超出随机队列容量";
    if (e == NETEASE_DIRECT_ERR_AUTH)
        return "登录已失效，请重新登录";
    if (e == NETEASE_DIRECT_ERR_UNAVAILABLE)
        return "暂无播放权限";
    if (a == PREVIOUS && e == ESP_ERR_NOT_FOUND)
        return "没有更早的播放记录";
    if (!eva_connected() && a < SCAN)
        return "Wi-Fi 已断开";
    if ((a == OPEN || a == QR) && e == ESP_ERR_TIMEOUT)
        return "登录超时，请刷新二维码";
    if (e == ESP_ERR_TIMEOUT)
        return "请求超时，请重试";
    int status = ui.qq ? qqmusic_last_http() : netease_last_http();
    if (a <= PREVIOUS && e == ESP_ERR_INVALID_RESPONSE && status >= 400) {
        snprintf(info, 64, "音乐服务异常 / HTTP %d", status);
        return info;
    }
    if (e == ESP_ERR_INVALID_RESPONSE)
        return "服务返回异常，请重试";
    if (e == ESP_ERR_INVALID_SIZE)
        return "数据过大，请重新选择";
    return esp_err_to_name(e);
}
static void work(void *ctx) {
    unsigned retries = 0;
    for (;;) {
        // 可选资源等待期间仍能立即接收前台任务。超时只检查媒体，不重复执行上个操作。
        TickType_t wait = retries ? pdMS_TO_TICKS(retries == 9 ? 450 : 1500) : portMAX_DELAY;
        if (!ulTaskNotifyTake(pdTRUE, wait)) {
            if (retries) {
                --retries;
                if (!eva_media_deferred())
                    retries = 0;
                if (!retries) audio_stream_prefetch(true);
            }
            continue;
        }
        retries = 0;
        eva_lock();
        eva_action_t a = operation;
        bool skip = cancelled;
        if (!skip)
            bounded_http_resume();
        eva_unlock();
        // 前台请求优先，基础下载队列一直工作。仅在确实要发请求时等待可用空间。
        if (!skip && (a == LISTS || a == TRACKS || (a >= PLAY && a <= PREVIOUS) ||
                      a == CHECK || a == TOGGLE_ORDER)) {
            audio_stream_prefetch(false);
            skip = cancelled;
        }
        esp_err_t e = ESP_OK;
        if (skip) {
            e = ESP_ERR_INVALID_STATE;
        } else if (a == STOP) {
            eva_lock();
            eva_stop_radio();
            eva_unlock();
            eva_release_music();
            for (int i = 0; i < 200 && (eva_radio_player_busy() || audio_stream_is_active()); i++)
                vTaskDelay(pdMS_TO_TICKS(50));
            if (eva_radio_player_busy() || audio_stream_is_active())
                e = ESP_ERR_TIMEOUT;
        } else if (a >= SCAN)
            e = eva_network_run(a);
        else if (a == LOOKUP || a == REPAIR)
            e = eva_find_stations(a);
        else
            e = eva_music_run(a);
        eva_lock();
        if (a == AP && cancelled) {
            eva_unlock();
            esp_err_t close_error = eva_network_run(AP_CLOSE);
            if (close_error != ESP_OK)
                ESP_LOGE("eva", "hotspot close: %s", esp_err_to_name(close_error));
            eva_lock();
        }
        active = false;
        ui.switching = false;
        if (!cancelled) {
            char info[64];
            if (e != ESP_OK)
                ESP_LOGW("eva", "operation %d: %s", a, esp_err_to_name(e));
            if ((a == OPEN || a == QR) && ui.retry == LISTS)
                a = LISTS;
            int slot = a == OPEN || a == QR           ? 0
                       : a == LISTS                   ? 1
                       : a == TRACKS                  ? 2
                       : (a >= PLAY && a <= PREVIOUS) ? 3
                                                      : -1;
            if (slot >= 0)
                ui.business[ui.qq][slot] = e == ESP_OK ? 1 : -1;
            if (a == SIGN_OUT && e == ESP_OK)
                memset(ui.business[ui.account_qq], 0, sizeof(ui.business[0]));
            if (e == EVA_WIFI_UNSAVED) {
                memset(ui.password, 0, sizeof(ui.password));
                eva_notice("已连接 Wi-Fi", "凭据未保存，重启后失效", NETWORK, NONE);
            } else if (e == EVA_LIST_CHANGED) {
                if (a != PLAY && a != TRACKS && ui.active_list >= 0)
                    ui.list_index = ui.active_list;
                ui.offset = 0;
                ui.track_index = 0;
                ui.parent = LIBRARY;
                eva_notice("歌单已更新", "按 OK 刷新并重新选歌", LIBRARY, TRACKS);
            } else if (e == NETEASE_DIRECT_ERR_AUTH && a <= PREVIOUS) {
                ui.parent = PLATFORM;
                eva_notice("登录已失效", "请重新扫码登录", PLATFORM, QR);
            } else if (e == NETEASE_DIRECT_ERR_UNAVAILABLE && a >= PLAY && a <= PREVIOUS) {
                eva_notice("暂无播放权限", "请选择其他歌曲", SONGS, NONE);
                ui.select_other = true;
            } else {
                eva_complete(a, e == ESP_OK, e == ESP_OK ? "" : reason(a, e, info));
            }
        }
        if (cancelled && ui.retry == STOP) {
            eva_job(STOP);
        }
        // 翻页、修改播放模式或切歌失败后，继续处理被前台操作打断的歌词和封面。
        bool enrich = !cancelled && !active && ui.playing && !ui.radio && a >= LISTS && a <= TOGGLE_ORDER;
        eva_unlock();
        // 快速连续切歌时优先处理下一次按键，避免为刚离开的歌曲启动歌词 TLS 握手。
        if (enrich && e == ESP_OK && a >= PLAY && a <= PREVIOUS)
            retries = 9;
        else if (enrich && eva_media_deferred())
            retries = 8;
        if (!retries) audio_stream_prefetch(true);
    }
}
bool eva_job_active(void) { return active; }
bool eva_job(eva_action_t action) {
    if (!worker || active)
        return false;
    active = true;
    // 上一首的可选下载可能还占用 worker，让前台操作优先。
    bounded_http_cancel();
    cancelled = false;
    operation = action;
    xTaskNotifyGive(worker);
    return true;
}
void eva_cancel(void) {
    if (active && operation != STOP && operation != AP_CLOSE) {
        cancelled = true;
        bounded_http_cancel();
        /* 请求准备阶段取消时，旧音频仍归播放器持有。 */
    }
}
void eva_services_tick(void) {
    eva_network_tick();
    eva_fm_tick();
    eva_music_tick();
}
void eva_services_init(void) {
    eva_mutex = xSemaphoreCreateMutex();
    if (!eva_mutex)
        abort();
    esp_err_t err = eva_settings_load(&ui.settings);
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND)
        ESP_LOGW("eva", "settings: %d", err);
    uint8_t pref[2];
    if (eva_get("preferences", pref, 2) && pref[0] < 3 && pref[1] <= 100) {
        ui.home = pref[0];
        ui.volume = pref[1];
    } else {
        nvs_handle_t n;
        if (nvs_open("eva_music", NVS_READONLY, &n) == ESP_OK) {
            uint8_t volume = 0;
            if (nvs_get_u8(n, "volume", &volume) == ESP_OK && volume <= 100)
                ui.volume = volume;
            nvs_close(n);
        }
    }
    err = eva_network_init();
    if (err != ESP_OK)
        ESP_LOGE("eva", "network initialization failed: %s", esp_err_to_name(err));
    if (xTaskCreate(work, "eva_worker", 10240, NULL, 3, &worker) != pdPASS) {
        eva_notice("内存不足", "无法启动网络任务", HOME, NONE);
    }
}
