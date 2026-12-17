#include "eva_services.h"
#include "eva_paint.h"
#include "music_provider.h"
#include "music_artwork.h"
#include "music_qr_image.h"
#include "music_playback_order.h"
#include "music_lyrics.h"
#include "netease_direct_adapter.h"
#include "qqmusic_login.h"
#include "audio_stream.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_random.h"
#include "esp_log.h"
#include "src/libs/qrcode/qrcodegen.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static music_playback_order_t order;
static int64_t prepared_list;
static int64_t ids[EVA_LIST_PAGE_SIZE + 1];
static uint64_t active_revision;
static netease_track_t deferred_track;
// 仅 worker 访问。随机切歌可保留刚离开的同歌单页面，不缓存播放地址。
typedef struct {
    netease_track_list_t *data;
    int64_t time, list;
    unsigned offset;
} track_page_t;
static track_page_t current_page, previous_page;
static void drop_page(track_page_t *page) {
    free(page->data);
    *page = (track_page_t){0};
}
static bool media_pending, cover_pending;
static unsigned cover_attempts, lyric_attempts;
static char *lyrics;
static lv_image_dsc_t cover, qr;
static uint8_t *netease_bits;
static bool armed;
static unsigned last_lyrics;
static bool rng(void *ctx, uint32_t *v) {
    *v = esp_random();
    return true;
}
static bool guard(void *ctx) {
    eva_lock();
    if (cancelled) {
        eva_unlock();
        return false;
    }
    return true;
}
static void release(void *ctx) { eva_unlock(); }
static void clear_qr(void) {
    eva_lock();
    ui.qr_size = 0;
    ui.qr_bits = NULL;
    ui.qr_scanned = false;
    eva_unlock();
    free(netease_bits);
    netease_bits = NULL;
    music_qr_image_clear(&qr);
}
static void clear_song(void) {
    eva_lock();
    ui.cover = NULL;
    ui.artist_photo = false;
    ui.playing = false;
    ui.paused = false;
    armed = false;
    media_pending = false;
    cover_pending = false;
    memset(ui.lyrics, 0, sizeof(ui.lyrics));
    ui.lyric_at = 0;
    ui.leaving_lyric[0] = 0;
    free(lyrics);
    lyrics = NULL;
    free((void *)cover.data);
    memset(&cover, 0, sizeof(cover));
    eva_unlock();
}
void eva_release_music(void) {
    prepared_list = 0;
    drop_page(&current_page);
    drop_page(&previous_page);
    audio_stream_stop();
    clear_qr();
    clear_song();
    music_playback_order_clear(&order);
    music_provider_close();
}
static void show_qr(const uint8_t *data, int size) {
    eva_lock();
    if (!cancelled) {
        ui.qr_bits = data;
        ui.qr_size = size;
        eva_goto(LOGIN, 0);
    }
    eva_unlock();
}
static esp_err_t login_netease(void) {
    netease_qr_start_t q;
    esp_err_t e = direct_adapter_qr_start(&q);
    if (e != ESP_OK)
        return e;
    enum { MAX_VER = 14, BYTES = qrcodegen_BUFFER_LEN_FOR_VERSION(MAX_VER) };
    uint8_t temp[BYTES], code[BYTES];
    if (!qrcodegen_encodeText(q.qr_payload, temp, code, qrcodegen_Ecc_LOW, 1, MAX_VER, qrcodegen_Mask_AUTO,
                              true))
        return ESP_ERR_INVALID_SIZE;
    int n = qrcodegen_getSize(code), stride = (n + 7) / 8;
    netease_bits = calloc(stride, n);
    if (!netease_bits)
        return ESP_ERR_NO_MEM;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++)
            if (!qrcodegen_getModule(code, x, y))
                netease_bits[y * stride + x / 8] |= 128 >> (x % 8);
    show_qr(netease_bits, n);
    int64_t deadline = esp_timer_get_time() + 180000000;
    while (!cancelled && esp_timer_get_time() < deadline) {
        for (int i = 0; i < 18 && !cancelled; i++)
            vTaskDelay(pdMS_TO_TICKS(100));
        if (cancelled)
            break;
        netease_qr_status_t r;
        e = direct_adapter_qr_poll(q.login_id, &r);
        if (e != ESP_OK)
            return e;
        if (r.state == NETEASE_QR_CONFIRMED)
            return ESP_OK;
        if (r.state == NETEASE_QR_FAILED)
            return ESP_ERR_INVALID_RESPONSE;
        if (r.state == NETEASE_QR_EXPIRED)
            return ESP_ERR_TIMEOUT;
        eva_lock();
        ui.qr_scanned = r.state == NETEASE_QR_SCANNED;
        eva_unlock();
    }
    return ESP_ERR_TIMEOUT;
}
static esp_err_t login_qq(void) {
    qqmusic_login_qr_t *q = calloc(1, sizeof(*q));
    if (!q)
        return ESP_ERR_NO_MEM;
    qqmusic_login_connection_t *conn = NULL;
    esp_err_t e = qqmusic_login_create_qr(q);
    int64_t deadline = esp_timer_get_time() + 1000000LL * q->expires_seconds;
    if (e == ESP_OK && !cancelled)
        e = qqmusic_login_connect(q->id, &conn);
    if (e == ESP_OK && !cancelled)
        e = music_qr_image_decode(q->png, q->png_length, &qr);
    memset(q, 0, sizeof(*q));
    free(q);
    bool displayed = false, confirmed = false;
    while (e == ESP_OK && !cancelled && esp_timer_get_time() < deadline) {
        if (qqmusic_login_ready(conn) && !displayed) {
            show_qr(qr.data + 8, qr.header.w);
            displayed = true;
        }
        qqmusic_login_state_t state;
        char *token = NULL;
        e = qqmusic_login_poll(conn, &state, &token);
        if (e == ESP_OK && !cancelled) {
            if (state == QQMUSIC_LOGIN_SCANNED) {
                eva_lock();
                ui.qr_scanned = true;
                eva_unlock();
            }
            if (state == QQMUSIC_LOGIN_EXPIRED)
                e = ESP_ERR_TIMEOUT;
            if (state == QQMUSIC_LOGIN_CANCELED || state == QQMUSIC_LOGIN_REJECTED)
                e = QQMUSIC_ERR_REJECTED;
            if (state == QQMUSIC_LOGIN_CONFIRMED && token && displayed && guard(NULL)) {
                e = qqmusic_client_accept(music_provider_qq_client(), token);
                confirmed = e == ESP_OK;
                eva_unlock();
            }
        }
        if (token) {
            volatile char *p = token;
            size_t n = strlen(token);
            while (n--)
                *p++ = 0;
            free(token);
        }
        if (confirmed)
            break;
    }
    qqmusic_login_close(conn);
    return confirmed ? ESP_OK : e == ESP_OK ? ESP_ERR_TIMEOUT : e;
}
static bool again(esp_err_t e) {
    if (cancelled || e == ESP_OK || e == NETEASE_DIRECT_ERR_AUTH || e == NETEASE_DIRECT_ERR_UNAVAILABLE ||
        e == ESP_ERR_INVALID_ARG || e == ESP_ERR_INVALID_SIZE)
        return false;
    drop_page(&previous_page);
    netease_direct_client_release_connection();
    vTaskDelay(pdMS_TO_TICKS(350));
    return !cancelled;
}
// 歌单和曲目请求会与播放下载并存。低内存时先让出 7200 字节，旧歌仍可继续播放。
static void make_request_room(void) {
#if defined(ESP_PLATFORM) && !defined(EVA_HOST_FLOW)
    if (cover.data && heap_caps_get_free_size(MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL) < 65536) {
        eva_lock();
        ui.cover = NULL;
        ui.artist_photo = false;
        free((void *)cover.data);
        memset(&cover, 0, sizeof(cover));
        cover_pending = true;
        cover_attempts = 0;
        eva_unlock();
    }
    // 保留暂停位置和未播放的字节。空闲堆足够时直接发请求，无需等扩展队列排空。
    const unsigned caps = MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL;
    for (int i = 0; i < 80 && !cancelled && audio_stream_state() == AUDIO_STREAM_PLAYING &&
         audio_stream_prefetch(false); ++i) {
        if (heap_caps_get_free_size(caps) >= 60U * 1024U &&
            heap_caps_get_largest_free_block(caps) >= 24U * 1024U)
            break;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (heap_caps_get_free_size(caps) < 48U * 1024U ||
        heap_caps_get_largest_free_block(caps) < 17U * 1024U)
        drop_page(&previous_page);
#endif
}
static esp_err_t lists(void) {
    make_request_room();
    eva_lock();
    unsigned offset = ui.requested_list_offset;
    bool qq = ui.qq;
    eva_unlock();
    netease_playlist_list_t *p = calloc(1, sizeof(*p));
    if (!p)
        return ESP_ERR_NO_MEM;
    esp_err_t e = music_provider_playlists(offset, p);
    if (again(e))
        e = music_provider_playlists(offset, p);
    if (e == ESP_OK && (p->count > EVA_LIST_PAGE_SIZE || (offset && !p->count) ||
                        (!qq && p->truncated && p->count != EVA_LIST_PAGE_SIZE)))
        e = ESP_ERR_INVALID_RESPONSE;
    if (e == ESP_OK && !cancelled) {
        eva_lock();
        if (cancelled) {
            eva_unlock();
            free(p);
            return ESP_ERR_INVALID_STATE;
        }
        if (ui.active_list >= 0 && ui.active_list < EVA_PLAYING_SLOT) {
            ids[EVA_PLAYING_SLOT] = ids[ui.active_list];
            strcpy(ui.lists[EVA_PLAYING_SLOT], ui.lists[ui.active_list]);
            ui.active_list = EVA_PLAYING_SLOT;
        }
        ui.list_offset = offset;
        ui.list_index = 0;
        ui.list_count = p->count;
        ui.limited = p->truncated;
        ui.partial_library = p->favorites_failed;
        for (int i = 0; i < p->count; i++) {
            ids[i] = p->items[i].id;
            if (ui.active_list == EVA_PLAYING_SLOT && ids[i] == ids[EVA_PLAYING_SLOT])
                ui.active_list = i;
            strcpy(ui.lists[i], p->items[i].name);
            ui.list_sizes[i] = p->items[i].track_count;
        }
        // 此时曲目缓存仍属于原歌单，返回播放器后必须按实际 ID 重新装载。
        ui.shown_list = 0;
        ui.track_count = 0;
        ui.shown_revision = 0;
        eva_unlock();
    }
    free(p);
    return e;
}
static esp_err_t tracks(int list, unsigned offset, netease_track_list_t *p) {
    if (list < 0 || list > EVA_PLAYING_SLOT || cancelled)
        return ESP_ERR_INVALID_STATE;
    make_request_room();
    esp_err_t e = music_provider_tracks(ids[list], 8, offset, p);
    if (again(e)) {
        // 网络层失败不影响已完整校验的歌单 ID。仅在内容异常时重新拉取整份列表。
        if (e == ESP_ERR_INVALID_RESPONSE)
            netease_direct_invalidate_tracks();
        e = music_provider_tracks(ids[list], 8, offset, p);
    }
    // 短页继续从服务端返回的游标读取，向 UI 交付对齐的 8 首逻辑页。
    while (e == ESP_OK && p->has_next_offset && p->count < 8 && !cancelled) {
        unsigned next = offset + p->count;
        if (!p->count || next != (unsigned)p->next_offset || next >= p->total_count)
            return ESP_ERR_INVALID_RESPONSE;
        netease_track_list_t *extra = calloc(1, sizeof(*extra));
        if (!extra)
            return ESP_ERR_NO_MEM;
        e = music_provider_tracks(ids[list], 8, next, extra);
        if (e == ESP_OK && (extra->total_count != p->total_count || extra->revision != p->revision))
            e = EVA_LIST_CHANGED;
        if (e == ESP_OK && (!extra->count || extra->count > 8))
            e = ESP_ERR_INVALID_RESPONSE;
        if (e == ESP_OK) {
            size_t n = extra->count;
            if (n > 8 - p->count)
                n = 8 - p->count;
            memcpy(p->items + p->count, extra->items, n * sizeof(*p->items));
            p->count += n;
            p->next_offset = offset + p->count;
            p->has_next_offset = (unsigned)p->next_offset < p->total_count;
        }
        free(extra);
    }
    return e;
}
static void prepare_shuffle(int list) {
    // 首次打开歌单时已有曲目数。复用尚未播放的队列，向现有 ID 请求提供前几首的位置。
    if (list < 0 || list >= EVA_LIST_PAGE_SIZE || (order.total && !prepared_list) ||
        music_provider_platform() != MUSIC_PLATFORM_NETEASE)
        return;
    eva_lock();
    int total = ui.list_sizes[list];
    bool prepare = ui.shuffle && ui.active_list < 0;
    eva_unlock();
    const unsigned limit = 32768 / (3 * sizeof(uint16_t));
    if (!prepare || total < 2 || (unsigned)total > limit) return;
    // 列表 trackCount 可能少于详情 trackIds。多洗一页，绑定时过滤尾部无效位置。
    unsigned capacity = (unsigned)total + NETEASE_DIRECT_MAX_TRACKS;
    if (capacity > limit) capacity = limit;
    if (prepared_list != ids[list] || order.total != capacity) {
        music_playback_order_clear(&order);
        prepared_list = 0;
        music_playback_order_init(&order, &(music_playback_config_t){.rng = rng});
        if (music_playback_order_bind(&order, MUSIC_PLAYBACK_SHUFFLE, "", capacity, 0, 32768) != MUSIC_PLAYBACK_OK)
            return;
        prepared_list = ids[list];
    }
    uint32_t positions[NETEASE_DIRECT_HINTS];
    unsigned n = 0;
    for (unsigned i = 1; n < NETEASE_DIRECT_HINTS && i < order.total; ++i)
        if (order.queue[i] < total) positions[n++] = order.queue[i];
    netease_direct_hint_tracks(positions, n);
#ifdef EVA_DEVICE_TEST
    ESP_LOGI("music", "shuffle preview positions=%u", n);
#endif
}
static bool fresh_page(const track_page_t *page, int64_t list, int64_t now) {
    return page->data && page->data->count && page->list == list &&
           now >= page->time && now - page->time < 25000000;
}
static esp_err_t read_page(int list, unsigned offset, bool refresh, netease_track_list_t **out) {
    if (list < 0 || list > EVA_PLAYING_SLOT || cancelled)
        return ESP_ERR_INVALID_STATE;
    int64_t now = esp_timer_get_time();
    if (refresh || order.mode != MUSIC_PLAYBACK_SHUFFLE ||
        !fresh_page(&previous_page, ids[list], now))
        drop_page(&previous_page);
    if (previous_page.data && previous_page.offset == offset) {
        track_page_t tmp = current_page;
        current_page = previous_page;
        previous_page = tmp;
    }
    if (!refresh && fresh_page(&current_page, ids[list], now) && current_page.offset == offset) {
        *out = current_page.data;
        ESP_LOGI("music", "metadata cache hit age_ms=%u", (unsigned)((now - current_page.time) / 1000));
        return ESP_OK;
    }
    drop_page(&previous_page);
    if (!refresh && order.mode == MUSIC_PLAYBACK_SHUFFLE && fresh_page(&current_page, ids[list], now)) {
        previous_page = current_page;
        current_page = (track_page_t){0};
    } else
        drop_page(&current_page);
    netease_track_list_t *p = calloc(1, sizeof(*p));
    if (!p && previous_page.data) {
        drop_page(&previous_page);
        p = calloc(1, sizeof(*p));
    }
    if (!p) return ESP_ERR_NO_MEM;
    if (refresh) prepare_shuffle(list);
    esp_err_t e = tracks(list, offset, p);
    if (refresh) netease_direct_hint_tracks(NULL, 0);
    if (cancelled || e != ESP_OK) {
        free(p);
        return cancelled ? ESP_ERR_INVALID_STATE : e;
    }
    if (previous_page.data && (previous_page.data->revision != p->revision ||
                               previous_page.data->total_count != p->total_count))
        drop_page(&previous_page);
    current_page = (track_page_t){p, esp_timer_get_time(), ids[list], offset};
    *out = p;
    return ESP_OK;
}
static void publish(int list, unsigned offset, netease_track_list_t *p) {
    ui.list_index = list;
    ui.offset = offset;
    ui.total = p->total_count;
    ui.shown_revision = p->revision;
    ui.track_count = p->count;
    ui.more_tracks = p->has_next_offset;
    for (int i = 0; i < p->count; i++)
        strcpy(ui.tracks[i], p->items[i].name);
}
static esp_err_t bind(music_playback_order_t *o, bool shuffle, int list, unsigned total, unsigned current,
                      uint64_t revision) {
    char key[128];
    snprintf(key, sizeof(key), "%d/%s/%lld/%llu", music_provider_platform(), music_provider_account(),
             (long long)ids[list], (unsigned long long)revision);
    if (o == &order && prepared_list) {
        bool match = shuffle && prepared_list == ids[list];
        prepared_list = 0;
        if (match && music_playback_order_start_prepared(o, key, total, current)) {
#ifdef EVA_DEVICE_TEST
            ESP_LOGI("music", "shuffle preview used=%d", 1);
#endif
            return ESP_OK;
        }
    }
    if (o->storage && o->total != total)
        music_playback_order_clear(o);
    if (!o->storage)
        music_playback_order_init(o, &(music_playback_config_t){.rng = rng});
    else
        music_playback_order_cancel(o);
    music_playback_result_t r = music_playback_order_bind(
        o, shuffle ? MUSIC_PLAYBACK_SHUFFLE : MUSIC_PLAYBACK_SEQUENTIAL, key, total, current, 32768);
    return r == MUSIC_PLAYBACK_OK ? ESP_OK : r == MUSIC_PLAYBACK_BUDGET ? EVA_QUEUE_LIMIT : ESP_ERR_NO_MEM;
}
static esp_err_t switch_mode(void) {
    music_playback_order_t next = {0};
    eva_lock();
    bool shuffle = !ui.shuffle;
    int list = ui.active_list;
    eva_unlock();
    esp_err_t e = ESP_OK;
    if (list >= 0 && order.total)
        e = bind(&next, shuffle, list, order.total, order.current, active_revision);
    eva_lock();
    if (e == ESP_OK && !cancelled)
        e = eva_put(music_provider_platform() ? "shuffle_q" : "shuffle_n", &shuffle, sizeof(shuffle));
    if (e == ESP_OK && !cancelled) {
        music_playback_order_clear(&order);
        order = next;
        prepared_list = 0;
        if (!shuffle) drop_page(&previous_page);
        ui.shuffle = shuffle;
    } else
        music_playback_order_clear(&next);
    eva_unlock();
    return e;
}
// 音频已有首帧后，复用同一个 worker 加载附属资源。新操作优先。
static bool optional_ready(void) {
    eva_lock();
    bool ready = !cancelled && !eva_job_active() && ui.playing && !ui.radio;
    eva_unlock();
    if (!ready || audio_stream_state() == AUDIO_STREAM_BUFFERING)
        return false;
#ifdef ESP_PLATFORM
#ifndef EVA_HOST_FLOW
    ready = ready && heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL) >= 16384 &&
            heap_caps_get_free_size(MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL) >= 49152;
#endif
#endif
    return ready;
}
static void load_lyrics(const netease_track_t *t) {
    if (!optional_ready()) {
        eva_lock();
        strcpy(ui.lyrics[1], "歌词暂不可用");
        eva_unlock();
        return;
    }
    char *lrc = calloc(8192, 1);
    esp_err_t e = lrc ? music_provider_lyrics(t, lrc, 8192) : ESP_ERR_NO_MEM;
    netease_direct_client_release_connection();
    eva_lock();
    bool interrupted = cancelled || (e != ESP_OK && eva_job_active());
    eva_unlock();
    if (interrupted) {
        free(lrc);
        return;
    }
    // 与播放并行的首次连接可能因内存碎片或网络抖动失败。让出 worker，稍后只补一次。
    if (e != ESP_OK && e != ESP_ERR_NOT_FOUND && e != ESP_ERR_INVALID_SIZE &&
        e != ESP_ERR_INVALID_ARG && e != ESP_ERR_INVALID_RESPONSE &&
        e != NETEASE_DIRECT_ERR_AUTH && e != NETEASE_DIRECT_ERR_UNAVAILABLE && !lyric_attempts) {
        lyric_attempts++;
        drop_page(&previous_page);
        free(lrc);
        return;
    }
    media_pending = false;
    music_lyrics_kind_t kind = e == ESP_OK ? music_lyrics_classify(lrc) : MUSIC_LYRICS_EMPTY;
    if (kind == MUSIC_LYRICS_TIMED) {
        char *compact = realloc(lrc, strlen(lrc) + 1);
        if (compact)
            lrc = compact;
    }
    const char *label = e == ESP_ERR_INVALID_SIZE           ? "歌词过长"
                        : e != ESP_OK                       ? "未能加载歌词"
                        : kind == MUSIC_LYRICS_INSTRUMENTAL ? "纯音乐 / 无歌词"
                        : kind == MUSIC_LYRICS_UNTIMED      ? "歌词未标注时间"
                                                            : "暂无歌词";
    eva_lock();
    if (kind == MUSIC_LYRICS_TIMED) {
        lyrics = lrc;
        music_lyrics_rows(lyrics, audio_stream_elapsed_ms(), ui.duration * 1000, eva_width, ui.lyrics);
        lrc = NULL;
    } else
        strcpy(ui.lyrics[1], label);
    eva_unlock();
    free(lrc);
}
bool eva_media_deferred(void) {
    if (media_pending)
        load_lyrics(&deferred_track);
    if (media_pending || !cover_pending || !optional_ready())
        return media_pending || cover_pending;
    char address[384];
    esp_err_t e = music_provider_cover_url(&deferred_track, address, sizeof(address));
    netease_direct_client_release_connection();
    if (e == ESP_OK) {
        if (!optional_ready())
            return true;
        e = music_artwork_load(address, &cover, cover_attempts != 0);
    }
    eva_lock();
    if (e == ESP_OK) {
        ui.cover = cover.data;
        ui.artist_photo = ui.qq && strstr(address, "/music/photo_new/T001R") != NULL;
        cover_pending = false;
    } else if (!cancelled && !eva_job_active()) {
        // 临时网络或内存故障仅补一次。无图片、无授权和不合规地址不再请求。
        cover_pending = ++cover_attempts < 2 && e != ESP_ERR_NOT_FOUND && e != ESP_ERR_INVALID_ARG &&
                        e != NETEASE_DIRECT_ERR_AUTH && e != NETEASE_DIRECT_ERR_UNAVAILABLE &&
                        e != ESP_ERR_INVALID_SIZE;
    }
    eva_unlock();
    if (e != ESP_OK)
        ESP_LOGW("music", "cover: %d", e);
    return cover_pending;
}
static esp_err_t play(eva_action_t a) {
    int64_t started = esp_timer_get_time();
    eva_lock();
    int list = a == PLAY ? ui.list_index : ui.active_list;
    unsigned target = a == REPLAY ? order.current : ui.offset + ui.track_index;
    uint64_t expected = a == PLAY ? ui.shown_revision : active_revision;
    bool shuffle = ui.shuffle;
    eva_unlock();
    if (cancelled || list < 0 || list > EVA_PLAYING_SLOT)
        return ESP_ERR_INVALID_STATE;
    music_playback_selection_t sel = {0};
    bool step = a == NEXT || a == PREVIOUS;
    if (step) {
        music_playback_result_t r = music_playback_order_peek(
            &order, a == NEXT ? MUSIC_PLAYBACK_NEXT : MUSIC_PLAYBACK_PREVIOUS, &sel);
        if (r == MUSIC_PLAYBACK_END && !shuffle && order.total) {
            step = false;
            target = a == NEXT ? 0 : order.total - 1;
        } else if (r != MUSIC_PLAYBACK_OK)
            return ESP_ERR_NOT_FOUND;
        else
            target = sel.index;
    }
    unsigned offset = target / 8 * 8;
    netease_track_list_t *p = NULL;
    netease_track_url_t *url = NULL;
    bool handed_off = false;
    bool hint = step && shuffle && music_provider_platform() == MUSIC_PLATFORM_NETEASE;
    if (hint) {
        uint32_t positions[NETEASE_DIRECT_HINTS];
        size_t n = music_playback_order_neighbors(&order, positions, NETEASE_DIRECT_HINTS);
        netease_direct_hint_tracks(positions, n);
    }
    esp_err_t e = read_page(list, offset, false, &p);
    if (hint) netease_direct_hint_tracks(NULL, 0);
    if (e != ESP_OK) return e;
    if (e == ESP_OK && ((expected && expected != p->revision) ||
                        (a != PLAY && p->total_count != order.total) || target >= p->total_count)) {
        netease_direct_invalidate_tracks();
        drop_page(&current_page);
        drop_page(&previous_page);
        return EVA_LIST_CHANGED;
    }
    if (e == ESP_OK && target - offset >= p->count)
        e = ESP_ERR_INVALID_RESPONSE;
    if (e == ESP_OK && shuffle && p->total_count > 32768 / (3 * sizeof(uint16_t)))
        e = EVA_QUEUE_LIMIT;
    if (e != ESP_OK) return e;
    netease_track_t *t = &p->items[target - offset];
    // 播放地址使用另一主机，先归还歌单 TLS 连接，再判断是否需要回收上一页。
    netease_direct_client_release_connection();
    make_request_room();
    if (e == ESP_OK && !cancelled) {
        url = calloc(1, sizeof(*url));
        e = url ? music_provider_url(t, 128000, url) : ESP_ERR_NO_MEM;
        if (url && again(e))
            e = music_provider_url(t, 128000, url);
    }
    netease_direct_client_release_connection();
    // 请求准备时仍由旧歌持有音频。至此才提交切换，禁止在交接中途再撤销。
    eva_lock();
    if (cancelled)
        e = ESP_ERR_INVALID_STATE;
    if (e == ESP_OK)
        ui.switching = handed_off = true;
    eva_unlock();
    if (handed_off) {
        audio_stream_stop();
        if (audio_stream_is_active())
            e = ESP_ERR_TIMEOUT;
        else {
            clear_song();
            if (!step && a != REPLAY)
                e = bind(&order, shuffle, list, p->total_count, target, p->revision);
        }
    }
    if (e == ESP_OK) {
        eva_lock();
        audio_stream_set_volume(ui.volume);
        eva_unlock();
        e = audio_stream_start(url->url);
        int64_t deadline = esp_timer_get_time() + 25000000;
        while (e == ESP_OK && !audio_stream_elapsed_ms() && !cancelled) {
            if (!audio_stream_is_active() || audio_stream_state() == AUDIO_STREAM_ERROR) {
                e = ESP_FAIL;
                break;
            }
            if (esp_timer_get_time() > deadline) {
                e = ESP_ERR_TIMEOUT;
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(30));
        }
    }
    eva_lock();
    if (cancelled)
        e = ESP_ERR_INVALID_STATE;
    if (e == ESP_OK && step && music_playback_order_commit(&order, &sel) != MUSIC_PLAYBACK_OK)
        e = ESP_ERR_INVALID_STATE;
    if (e == ESP_OK) {
        ESP_LOGI("music", "first PCM ms=%u", (unsigned)((esp_timer_get_time() - started) / 1000));
        active_revision = p->revision;
        deferred_track = *t;
        media_pending = cover_pending = true;
        cover_attempts = lyric_attempts = 0;
        strcpy(ui.lyrics[1], "正在加载歌词");
        publish(list, offset, p);
        ui.track_index = target - offset;
        ui.active_track = target;
        ui.active_list = list;
        ui.playing = true;
        ui.buffering = false;
        ui.radio = false;
        ui.paused = false;
        ui.duration = t->duration_ms / 1000;
        ui.elapsed = 0;
        strcpy(ui.song, t->name);
        strcpy(ui.artist, t->artist);
        ui.cover = cover.data;
        last_lyrics = ui.now - 500;
        armed = true;
    }
    eva_unlock();
    if (e != ESP_OK && handed_off)
        audio_stream_stop();
    free(url);
    return e;
}
esp_err_t eva_music_run(eva_action_t a) {
    if (a == OPEN || a == QR) {
        eva_release_music();
        if (audio_stream_is_active())
            return ESP_ERR_TIMEOUT;
        eva_lock();
        bool qq = ui.qq;
        ui.active_list = -1;
        ui.logged = false;
        ui.list_count = ui.track_count = 0;
        ui.list_offset = ui.requested_list_offset = 0;
        ui.limited = false;
        ui.shown_revision = 0;
        ui.list_index = 0;
        eva_unlock();
        esp_err_t e = music_provider_open(qq ? MUSIC_PLATFORM_QQ : MUSIC_PLATFORM_NETEASE);
        if (e != ESP_OK)
            return e;
        netease_direct_set_session_guard(guard, release, NULL);
        bool mode = false;
        if (!eva_get(qq ? "shuffle_q" : "shuffle_n", &mode, sizeof(mode)))
            mode = false;
        eva_lock();
        ui.shuffle = mode;
        eva_unlock();
        e = a == OPEN ? music_provider_restore() : ESP_ERR_NOT_FOUND;
        if ((e == ESP_ERR_NOT_FOUND || e == NETEASE_DIRECT_ERR_AUTH) && !cancelled) {
            e = qq ? login_qq() : login_netease();
            clear_qr();
        }
        eva_lock();
        if (e != ESP_OK || cancelled) {
            eva_unlock();
            return e;
        }
        memset(ui.business[qq], 0, sizeof(ui.business[qq]));
        ui.business[qq][0] = 1;
        ui.logged = true;
        eva_goto(WAITING, 0);
        ui.retry = LISTS;
        eva_unlock();
        return lists();
    }
    if (a == LISTS)
        return lists();
    if (a == SIGN_OUT) {
        eva_lock();
        bool qq = ui.account_qq;
        eva_unlock();
        eva_release_music();
        if (audio_stream_is_active())
            return ESP_ERR_TIMEOUT;
        esp_err_t e = music_provider_open(qq ? MUSIC_PLATFORM_QQ : MUSIC_PLATFORM_NETEASE);
        return e == ESP_OK ? music_provider_logout() : e;
    }
    if (a == TOGGLE_ORDER)
        return switch_mode();
    if (a == TRACKS) {
        netease_track_list_t *p = NULL;
        eva_lock();
        int list = ui.list_index;
        unsigned offset = ui.offset;
        eva_unlock();
        if (!offset)
            netease_direct_invalidate_tracks();
        esp_err_t e = read_page(list, offset, true, &p);
        eva_lock();
        if (e == ESP_OK && !cancelled)
            publish(list, offset, p);
        eva_unlock();
        return e;
    }
    return play(a);
}
void eva_toggle_music(void) {
    esp_err_t e = ui.paused ? audio_stream_resume() : audio_stream_pause();
    // 按键先于同一轮 tick 分发，曲末可能已经没有可暂停或恢复的解码任务。
    // 保留用户的暂停意图，下一次 OK 允许 tick 处理自然结束。错误交给重试页。
    audio_stream_state_t state = audio_stream_state();
    if (e == ESP_OK || (armed && (state == AUDIO_STREAM_STOPPED || state == AUDIO_STREAM_ERROR)))
        ui.paused = !ui.paused;
    else
        eva_notice("播放状态已改变", "请重新选择歌曲", SONGS, NONE);
}
void eva_music_tick(void) {
    if (!armed || ui.radio || !ui.playing || eva_job_active())
        return;
    unsigned ms = audio_stream_elapsed_ms();
    ui.elapsed = ms / 1000;
    ui.buffering = audio_stream_state() == AUDIO_STREAM_BUFFERING;
    if (lyrics && !ui.paused && ui.now - last_lyrics >= 100) {
        char rows[3][100];
        music_lyrics_rows(lyrics, ms, ui.duration * 1000, eva_width, rows);
        if (memcmp(rows, ui.lyrics, sizeof(rows))) {
            strcpy(ui.leaving_lyric, ui.lyrics[0]);
            ui.lyric_at = ui.now;
            memcpy(ui.lyrics, rows, sizeof(rows));
        }
        last_lyrics = ui.now;
    }
    // 用户浏览列表、配网或调整设置时，保留当前页面和编辑状态。
    if (audio_stream_is_active() || ui.page != PLAYER)
        return;
    if (audio_stream_state() == AUDIO_STREAM_ERROR) {
        armed = false;
        ui.playing = false;
        ui.paused = false;
        ui.offset = ui.active_track / 8 * 8;
        ui.track_index = ui.active_track % 8;
        ui.list_index = ui.active_list;
        ui.parent = SONGS;
        eva_notice("音频连接失败", "重试当前曲目", SONGS, REPLAY);
    } else if (!ui.paused && eva_job(NEXT)) {
        armed = false;
        ui.retry = NEXT;
        ui.parent = SONGS;
        eva_goto(WAITING, 0);
    }
}
