#include "eva_services.h"
#include "bounded_http.h"
#include "eva_radio_player.h"
#include "nvs.h"
#include "cJSON.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_timer.h"
#include "esp_log.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "freertos/task.h"

#define CAPACITY 24
#define HISTORY 12
// 索引只记录顺序，更新先写空闲槽，再一次提交索引。旧索引在写失败时仍然可读。
typedef struct {
    uint8_t count, slot[CAPACITY];
} station_index_t;
static const char *index_key(int src) { return src == 1 ? "fav_index" : "rec_index"; }
static void slot_key(char key[16], int src, int slot) {
    snprintf(key, 16, "%c%02u", src == 1 ? 'f' : 'r', (unsigned)slot);
}
static esp_err_t read_index(int src, station_index_t *idx) {
    memset(idx, 0, sizeof(*idx));
    esp_err_t e = eva_read(index_key(src), idx, sizeof(*idx));
    if (e == ESP_ERR_NVS_NOT_FOUND)
        return ESP_OK;
    if (e != ESP_OK)
        return e;
    int max = src == 1 ? CAPACITY : HISTORY;
    if (idx->count > max)
        return ESP_ERR_INVALID_RESPONSE;
    unsigned used = 0;
    for (int i = 0; i < idx->count; i++) {
        int slot = idx->slot[i];
        if (slot > max || (used & (1u << slot)))
            return ESP_ERR_INVALID_RESPONSE;
        used |= 1u << slot;
    }
    return ESP_OK;
}
static esp_err_t read_slot(int src, int slot, eva_station_t *out) {
    char key[16];
    slot_key(key, src, slot);
    esp_err_t e = eva_read(key, out, sizeof(*out));
    if (e == ESP_OK && !eva_station_valid(out))
        return ESP_ERR_INVALID_RESPONSE;
    return e;
}
static esp_err_t locate(int src, station_index_t *idx, int *pos) {
    esp_err_t e = read_index(src, idx);
    if (e != ESP_OK)
        return e;
    *pos = -1;
    eva_station_t row;
    for (int i = 0; i < idx->count; i++) {
        e = read_slot(src, idx->slot[i], &row);
        if (e == ESP_ERR_INVALID_RESPONSE || e == ESP_ERR_NVS_NOT_FOUND || e == ESP_ERR_INVALID_SIZE) {
            eva_hint("已跳过损坏的记录");
            memmove(idx->slot + i, idx->slot + i + 1, idx->count - i - 1);
            idx->count--;
            i--;
            continue;
        }
        if (e != ESP_OK)
            return e;
        if (!strcmp(row.uuid, ui.station.uuid))
            *pos = i;
    }
    return ESP_OK;
}
bool eva_saved(void) {
    station_index_t idx;
    int pos;
    if (locate(1, &idx, &pos) != ESP_OK) {
        eva_hint("无法读取收藏");
        return false;
    }
    return pos >= 0;
}
static esp_err_t update(int src, bool add) {
    station_index_t idx;
    int pos;
    esp_err_t e = locate(src, &idx, &pos);
    if (e != ESP_OK)
        return e;
    unsigned used = 0;
    for (int i = 0; i < idx.count; i++)
        used |= 1u << idx.slot[i];
    if (pos >= 0) {
        memmove(idx.slot + pos, idx.slot + pos + 1, idx.count - pos - 1);
        idx.count--;
    }
    if (add) {
        if (!eva_station_valid(&ui.station))
            return ESP_ERR_INVALID_ARG;
        if (src == 1 && idx.count == CAPACITY)
            return ESP_ERR_INVALID_SIZE;
        if (src == 2 && idx.count == HISTORY)
            idx.count--;
        int slot = 0;
        while (used & (1u << slot))
            slot++;
        char key[16];
        slot_key(key, src, slot);
        e = eva_put(key, &ui.station, sizeof(ui.station));
        if (e != ESP_OK)
            return e;
        int dest = src == 1 && pos >= 0 ? pos : 0;
        memmove(idx.slot + dest + 1, idx.slot + dest, idx.count - dest);
        idx.slot[dest] = slot;
        idx.count++;
    }
    return eva_put(index_key(src), &idx, sizeof(idx));
}
bool eva_favorite(bool add) {
    esp_err_t e = update(1, add);
    if (e != ESP_OK) {
        eva_notice(e == ESP_ERR_INVALID_SIZE ? "收藏已满" : "收藏未保存", "原有收藏保持不变", FM, NONE);
        return false;
    }
    ui.remembered = add;
    return true;
}
void eva_saved_list(int src) {
    station_index_t idx;
    ui.source = src;
    ui.station_count = 0;
    ui.more = false;
    int pos;
    if (locate(src, &idx, &pos) != ESP_OK) {
        eva_notice("读取记录失败", "请稍后重试", RADIO_MENU, NONE);
        return;
    }
    int start = ui.page_no * 6;
    if (start < 0)
        return;
    for (int i = start; i < idx.count && ui.station_count < 6; i++) {
        if (read_slot(src, idx.slot[i], &ui.stations[ui.station_count]) != ESP_OK) {
            ui.station_count = 0;
            eva_notice("读取记录失败", "请稍后重试", RADIO_MENU, NONE);
            return;
        }
        ui.station_count++;
    }
    ui.more = idx.count > start + 6;
}
static esp_err_t fetch(const char *url, char *buf, size_t size) {
    esp_http_client_config_t c = {.url = url,
                                  .timeout_ms = 6000,
                                  .crt_bundle_attach = esp_crt_bundle_attach,
                                  .user_agent = "FoloToy-EVA/2.0",
                                  .buffer_size = 1024};
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h)
        return ESP_ERR_NO_MEM;
    int64_t deadline = esp_timer_get_time() + 10000000;
    esp_err_t e = esp_http_client_open(h, 0);
    if (e == ESP_OK)
        e = bounded_http_start(h, deadline);
    if (e == ESP_OK && (esp_http_client_fetch_headers(h) < 0 || esp_http_client_get_status_code(h) != 200))
        e = ESP_ERR_INVALID_RESPONSE;
    size_t used = 0;
    while (e == ESP_OK && !cancelled) {
        if (used + 1 >= size) {
            e = ESP_ERR_INVALID_SIZE;
            break;
        }
        if (esp_timer_get_time() > deadline) {
            e = ESP_ERR_TIMEOUT;
            break;
        }
        int n = esp_http_client_read(h, buf + used, size - used - 1);
        if (n <= 0) {
            if (n < 0 || !esp_http_client_is_complete_data_received(h))
                e = ESP_ERR_INVALID_RESPONSE;
            break;
        }
        used += n;
    }
    buf[used] = 0;
    if (bounded_http_expired(h))
        e = ESP_ERR_TIMEOUT;
    bounded_http_stop(h);
    esp_http_client_cleanup(h);
    return e;
}
static bool requested, recorded, repairing, playing_more;
static unsigned requested_at;
static eva_station_t playing_list[6];
static int playing_count, playing_index, playing_source, playing_page;
static char mirror[64];
static bool valid_host(const char *host) {
    if (!host || strlen(host) >= sizeof(mirror))
        return false;
    size_t n = strspn(host, "abcdefghijklmnopqrstuvwxyz0123456789-");
    return n && !strcmp(host + n, ".api.radio-browser.info");
}
// 优先上次通过 HTTPS 实际查到目录的节点，失败后从其他入口发现可用节点。
static esp_err_t directory(const char *query, char *buf, size_t cap) {
    char hosts[6][64] = {{0}}, url[480];
    if (!mirror[0])
        eva_get("radio_host", mirror, sizeof(mirror));
    mirror[sizeof(mirror) - 1] = 0;
    int n = 0;
    if (valid_host(mirror))
        strcpy(hosts[n++], mirror);
    const char *bootstrap[] = {"de1.api.radio-browser.info", "de2.api.radio-browser.info"};
    for (int i = 0; i < 2; i++)
        if (strcmp(bootstrap[i], mirror))
            strcpy(hosts[n++], bootstrap[i]);
    esp_err_t e = ESP_FAIL;
    for (int i = 0; i < n && !cancelled; i++) {
        snprintf(url, sizeof(url), "https://%s/m3u/stations/%s", hosts[i], query);
        e = fetch(url, buf, cap);
        if (e == ESP_OK && !strncmp(buf, "#EXTM3U", 7)) {
            if (!cancelled && strcmp(mirror, hosts[i])) {
                memset(mirror, 0, sizeof(mirror));
                strcpy(mirror, hosts[i]);
                if (eva_put("radio_host", mirror, sizeof(mirror)) != ESP_OK)
                    ESP_LOGW("eva_fm", "directory preference not saved");
            }
            return ESP_OK;
        }
        if (e == ESP_OK)
            e = ESP_ERR_INVALID_RESPONSE;
        if (i || cancelled)
            continue;
        snprintf(url, sizeof(url), "https://%s/json/servers", hosts[1]);
        if (fetch(url, buf, cap) != ESP_OK || cancelled)
            continue;
        cJSON *servers = cJSON_Parse(buf), *row;
        cJSON_ArrayForEach(row, servers) {
            cJSON *name = cJSON_GetObjectItemCaseSensitive(row, "name");
            if (n >= 6)
                break;
            if (!cJSON_IsString(name) || !valid_host(name->valuestring))
                continue;
            int k = 0;
            while (k < n && strcmp(hosts[k], name->valuestring))
                k++;
            if (k == n)
                strcpy(hosts[n++], name->valuestring);
        }
        cJSON_Delete(servers);
    }
    return e;
}
esp_err_t eva_find_stations(eva_action_t a) {
    char query[320], city[24];
    eva_station_t old;
    eva_lock();
    old = ui.station;
    if (a == REPAIR) {
        strcpy(city, old.city);
        snprintf(query, sizeof(query), "byuuid/%s", old.uuid);
    } else {
        if (ui.auto_tune)
            strcpy(city, ui.station.city);
        else if (ui.city_index >= 0 && ui.city_index < ui.city_count && ui.city_index < 24)
            strcpy(city, ui.cities[ui.city_index]->name);
        else {
            eva_unlock();
            return ESP_ERR_INVALID_STATE;
        }
        char name[76] = {0};
        for (int i = 0; city[i]; i++)
            snprintf(name + 3 * i, 4, "%%%02X", (unsigned char)city[i]);
        snprintf(query, sizeof(query),
                 "search?countrycode=CN&name=%s&codec=MP3&hidebroken=true&limit=7&offset=%u", name,
                 6U * ui.page_no);
    }
    eva_unlock();
    char *buf = malloc(8192);
    eva_station_t *result = calloc(6, sizeof(*result));
    if (!buf || !result) {
        free(buf);
        free(result);
        return ESP_ERR_NO_MEM;
    }
    esp_err_t e = directory(query, buf, 8192);
    if (e == ESP_OK && !cancelled) {
        bool more = false;
        int count = eva_m3u_page(buf, city, result, &more);
        eva_lock();
        if (cancelled) {
            e = ESP_ERR_INVALID_STATE;
        } else if (a == REPAIR) {
            if (count != 1 || strcmp(old.uuid, result->uuid) || strcmp(old.name, result->name))
                e = ESP_ERR_INVALID_RESPONSE;
            else {
                ui.station_index = playing_index;
                ui.station_count = playing_count;
                memcpy(ui.stations, playing_list, sizeof(playing_list));
                ui.stations[playing_index] = *result;
                ui.source = playing_source;
                ui.page_no = playing_page;
                ui.more = playing_more;
                repairing = true;
            }
        } else {
            ui.station_count = count;
            ui.more = more;
            memcpy(ui.stations, result, sizeof(ui.stations));
        }
        eva_unlock();
    }
    free(result);
    free(buf);
    return e;
}
void eva_stop_radio(void) {
    requested = false;
    eva_radio_player_stop();
}
void eva_station_play(int index) {
    if (!eva_connected()) {
        eva_notice("Wi-Fi 未连接", "请检查网络设置", ui.page == FM || ui.auto_tune ? FM : STATIONS, NONE);
        return;
    }
    if (ui.page == FM) {
        ui.auto_tune = 0;
        ui.source = playing_source;
        ui.page_no = playing_page;
        ui.more = playing_more;
        ui.station_count = playing_count;
        memcpy(ui.stations, playing_list, sizeof(playing_list));
        if (index < 0 || index >= playing_count) {
            int direction = index < 0 ? -1 : 1;
            int page = direction < 0 ? playing_page - 1 : playing_more ? playing_page + 1 : 0;
            if (page >= 0 && page != playing_page) {
                ui.page_no = page;
                if (playing_source) {
                    eva_saved_list(playing_source);
                    if (ui.page == NOTICE)
                        return;
                    if (!ui.station_count) {
                        eva_hint("列表已更新，请重新选择");
                        return;
                    }
                    index = direction < 0 ? ui.station_count - 1 : 0;
                } else {
                    ui.parent = FM;
                    ui.retry = LOOKUP;
                    ui.auto_tune = direction;
                    if (eva_job(LOOKUP))
                        eva_goto(WAITING, 0);
                    else {
                        ui.auto_tune = 0;
                        eva_hint("上个操作尚未结束");
                    }
                    return;
                }
            } else
                index = index < 0 ? playing_count - 1 : 0;
        }
    }
    if (index < 0 || index >= ui.station_count)
        return;
    memcpy(playing_list, ui.stations, sizeof(playing_list));
    playing_count = ui.station_count;
    playing_more = ui.more;
    playing_page = ui.page_no;
    playing_source = ui.source;
    ui.on_air_count = playing_count;
    ui.on_air_index = ui.station_index = playing_index = index;
    if (strcmp(ui.station.uuid, ui.stations[index].uuid))
        repairing = false;
    ui.station = ui.stations[index];
    ui.playing = ui.radio = true;
    ui.paused = false;
    ui.remembered = eva_saved();
    recorded = false;
    eva_radio_player_stop();
    requested_at = ui.now;
    requested = true;
    strcpy(ui.detail, "正在连接电台");
    eva_goto(FM, 0);
}
void eva_station_pause(void) {
    if (ui.paused) {
        requested_at = ui.now;
        requested = true;
        ui.paused = false;
        strcpy(ui.detail, "正在连接电台");
    } else {
        eva_stop_radio();
        ui.paused = true;
    }
}
void eva_fm_tick(void) {
    if (!ui.radio || !ui.playing || ui.paused || (ui.page == WAITING && ui.retry == STOP))
        return;
    if (requested) {
        if (ui.page != FM)
            return;
        if (eva_radio_player_busy()) {
            if (ui.now - requested_at >= 10000) {
                requested = false;
                ui.paused = true;
                eva_notice("电台停止超时", "等待音频释放后重试", FM, NONE);
            }
            return;
        }
        requested = false;
        esp_err_t e = eva_radio_open(ui.station.url, ui.volume);
        if (e != ESP_OK) {
            ui.paused = true;
            eva_notice("电台启动失败", esp_err_to_name(e), FM, NONE);
        }
        return;
    }
    eva_radio_status_t state = eva_radio_player_status();
    if (state == EVA_RADIO_PLAYING && !recorded) {
        recorded = true;
        if (update(2, true) != ESP_OK) {
            ESP_LOGW("eva_fm", "recent station not saved");
            eva_hint("最近收听未保存");
        }
        if (repairing && ui.remembered && update(1, true) != ESP_OK)
            eva_hint("收藏地址未更新");
        repairing = false;
    }
    if (ui.page != FM)
        return;
    if (state == EVA_RADIO_FAILED) {
        ui.paused = true;
        ui.parent = FM;
        eva_notice("电台连接失败", "按 OK 重新查询地址", FM, REPAIR);
    } else
        strcpy(ui.detail, state == EVA_RADIO_PLAYING        ? "正在直播"
                          : state == EVA_RADIO_RECONNECTING ? "正在重连"
                          : state == EVA_RADIO_BUFFERING    ? "正在缓冲"
                                                            : "正在连接电台");
}
