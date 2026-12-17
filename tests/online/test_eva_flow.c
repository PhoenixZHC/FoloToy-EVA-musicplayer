/* 用真实播放、收藏与历史逻辑驱动离线流程，只替换网络、音频时钟与 NVS。 */
#include <assert.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eva_online.h"
#include "music_provider.h"
#include "music_playback_order.h"
#include "music_lyrics.h"
#include "music_artwork.h"
#include "netease_direct_client.h"
#include "audio_stream.h"
static unsigned char store[52][sizeof(eva_station_t)];
static size_t lengths[52];
static int key_id(const char *key) {
    if (!strcmp(key, "fav_index"))
        return 0;
    if (!strcmp(key, "rec_index"))
        return 1;
    return 2 + (key[0] == 'r' ? 25 : 0) + atoi(key + 1);
}
void eva_hint(const char *text) { snprintf(ui.hint, sizeof(ui.hint), "%s", text); }
static bool fail_read, fail_write, cancelled, first_error, reject_job;
static int retry, platform_id, unavailable;
static unsigned target, total = 17, page_cap = 8, hinted_next;
static uint32_t elapsed;
static _Atomic(audio_stream_state_t) s_state;
static atomic_bool s_running, s_pause_requested;
static eva_action_t pending;
eva_ui_t ui;
#define ESP_LOGW(...) ((void)0)
#define pdMS_TO_TICKS(n) (n)
static void vTaskDelay(int t) { (void)t; }
static int64_t now_us;
static int64_t esp_timer_get_time(void) { return now_us; }
static uint32_t esp_random(void) { return rand(); }
int eva_width(const char *text, int size) { return size; }
static void eva_lock(void) {}
static void eva_unlock(void) {}
bool eva_job_active(void) { return pending != NONE; }
bool eva_job(eva_action_t a) {
    if (reject_job)
        return false;
    pending = a;
    return true;
}
void eva_goto(eva_page_t page, int focus) {
    ui.page = page;
    ui.focus = focus;
}
void eva_notice(const char *m, const char *d, eva_page_t p, eva_action_t a) {
    ui.page = NOTICE;
    ui.retry = a;
}
static esp_err_t eva_put(const char *key, const void *src, size_t n) {
    if (fail_write)
        return ESP_FAIL;
    if (!strncmp(key, "shuffle_", 8)) {
        assert(!strcmp(key, platform_id ? "shuffle_q" : "shuffle_n"));
        return ESP_OK;
    }
    int i = key_id(key);
    assert(n <= sizeof(store[i]));
    memcpy(store[i], src, n);
    lengths[i] = n;
    return ESP_OK;
}
static esp_err_t eva_read(const char *key, void *dst, size_t n) {
    int i = key_id(key);
    if (fail_read)
        return ESP_FAIL;
    if (!lengths[i])
        return ESP_ERR_NVS_NOT_FOUND;
    assert(lengths[i] == n);
    memcpy(dst, store[i], n);
    return ESP_OK;
}
music_platform_t music_provider_platform(void) { return platform_id; }
const char *music_provider_account(void) { return "local-test"; }
void netease_direct_client_release_connection(void) {}
static unsigned invalidations;
void netease_direct_invalidate_tracks(void) { ++invalidations; }
void netease_direct_hint_tracks(const uint32_t *positions, size_t count) {
    assert(count <= NETEASE_DIRECT_HINTS);
    if (count) hinted_next = positions[0];
    for (size_t i = 0; i < count; ++i) assert(positions[i] < 100);
}
esp_err_t music_provider_playlists(uint32_t offset, netease_playlist_list_t *out) {
    if (offset == 40) return ESP_ERR_TIMEOUT;
    out->count = offset == 60 ? 1 : EVA_LIST_PAGE_SIZE;
    out->truncated = true;
    for (unsigned i = 0; i < out->count; ++i)
        out->items[i].id = 123 + offset + i;
    return ESP_OK;
}
esp_err_t music_provider_tracks(int64_t id, uint32_t limit, uint32_t offset, netease_track_list_t *p) {
    assert(limit == 8 && offset < total && id == 123);
    if (retry) {
        retry--;
        return ESP_ERR_TIMEOUT;
    }
    p->count = total - offset > 8 ? 8 : total - offset;
    if (p->count > page_cap)
        p->count = page_cap;
    p->next_offset = offset + p->count;
    p->has_next_offset = (unsigned)p->next_offset < total;
    p->revision = 1;
    p->total_count = total;
    for (unsigned i = 0; i < p->count; i++)
        p->items[i].id = offset + i;
    return ESP_OK;
}
esp_err_t music_provider_url(const netease_track_t *t, int bitrate, netease_track_url_t *url) {
    target = t->id;
    return unavailable ? NETEASE_DIRECT_ERR_UNAVAILABLE : ESP_OK;
}
esp_err_t music_provider_lyrics(const netease_track_t *t, char *s, size_t cap) {
    if (platform_id)
        return ESP_FAIL;
    strcpy(s, "[00:00.00]intro\n[00:01.00]line\n[00:02.00]end");
    return ESP_OK;
}
esp_err_t music_provider_cover_url(const netease_track_t *t, char *s, size_t cap) { return ESP_FAIL; }
esp_err_t music_artwork_load(const char *s, lv_image_dsc_t *d, bool smaller) { abort(); }
static void finish_decoder(audio_stream_state_t result) {
    s_state = result;
    s_pause_requested = false;
    s_running = false;
}
esp_err_t audio_stream_start(const char *s) {
    elapsed = first_error ? 0 : 1100;
    s_pause_requested = false;
    s_running = !first_error;
    s_state = first_error ? AUDIO_STREAM_ERROR : AUDIO_STREAM_PLAYING;
    return ESP_OK;
}
void audio_stream_stop(void) { finish_decoder(AUDIO_STREAM_STOPPED); }
esp_err_t audio_stream_set_volume(int n) { return ESP_OK; }
uint32_t audio_stream_elapsed_ms(void) { return elapsed; }
#include "eva_radio_model.h"
#define ESP_LOGI(tag, fmt, x) ((void)(x))
static eva_radio_status_t radio_status;
static bool radio_busy;
bool eva_connected(void) { return true; }
static bool eva_radio_player_busy(void) { return radio_busy; }
static void eva_radio_player_stop(void) { radio_status = EVA_RADIO_STOPPED; }
static eva_radio_status_t eva_radio_player_status(void) { return radio_status; }
static esp_err_t eva_radio_open(const char *url, int volume) {
    assert(!radio_busy && !strcmp(url, ui.station.url));
    radio_status = EVA_RADIO_BUFFERING;
    return ESP_OK;
}
static const char *esp_err_to_name(int err) { return "error"; }
static esp_err_t directory(const char *query, char *buf, size_t cap) {
    assert(strstr(query, "byuuid/") || strstr(query, "limit=7&offset=6"));
    snprintf(buf, cap,
             "#EXTM3U\n#RADIOBROWSERUUID:00000000-0000-0000-0000-000000000021\n"
             "#EXTINF:1,测试台\nhttps://example.invalid/%s\n",
             strstr(query, "byuuid/") ? "new" : "next");
    return ESP_OK;
}
#include "flow.inc"

static void prepared_shuffle_flow(void) {
    ui = (eva_ui_t){.page = SONGS, .active_list = -1, .shuffle = true, .list_sizes = {17}};
    ids[0] = 123;
    netease_track_list_t *page;
    assert(read_page(0, 0, true, &page) == ESP_OK && prepared_list == 123 && hinted_next);
    unsigned predicted = hinted_next;
    assert(!music_playback_order_start_prepared(&order, "stale", 26, 0));
    assert(bind(&order, true, 0, 17, 7, 12345) == ESP_OK && !prepared_list);
    assert(order.current == 7 && strstr(order.identity, "/123/12345"));
    music_playback_selection_t sel;
    assert(music_playback_order_peek(&order, MUSIC_PLAYBACK_NEXT, &sel) == MUSIC_PLAYBACK_OK);
    assert(sel.index == (predicted == 7 ? 0 : predicted));
    assert(!music_playback_order_start_prepared(&order, "busy", 17, 1));
    music_playback_order_clear(&order);
    drop_page(&current_page);
}
static void music_flow(void) {
    ui = (eva_ui_t){.page = PLAYER, .track_index = 7};
    pending = NONE;
    ids[0] = 123;
    page_cap = 3;
    netease_track_list_t page = {0};
    assert(tracks(0, 0, &page) == ESP_OK && page.count == 8 && page.items[7].id == 7);
    assert(tracks(0, 8, &page) == ESP_OK && page.count == 8 && page.items[0].id == 8 &&
           page.items[7].id == 15);
    page_cap = 8;
    retry = 1;
    unsigned before = invalidations;
    assert(play(PLAY) == ESP_OK && order.current == 7 && retry == 0);
    assert(invalidations == before);
    retry = 1;
    netease_track_list_t *cached = NULL;
    assert(read_page(0, 0, false, &cached) == ESP_OK && cached == current_page.data && retry == 1);
    now_us += 25000000;
    assert(read_page(0, 0, false, &cached) == ESP_OK && retry == 0);
    s_state = AUDIO_STREAM_BUFFERING;
    assert(eva_media_deferred() && cover_attempts == 0);
    s_state = AUDIO_STREAM_PLAYING;
    if (platform_id)
        assert(eva_media_deferred() && media_pending && lyric_attempts == 1 && !cover_attempts);
    assert(eva_media_deferred() && cover_attempts == 1);
    assert(!eva_media_deferred() && cover_attempts == 2);
    assert(!eva_media_deferred() && cover_attempts == 2);
    eva_music_tick();
    assert(!strcmp(ui.lyrics[1], platform_id ? "未能加载歌词" : "line"));
    eva_toggle_music();
    assert(ui.paused && audio_stream_state() == AUDIO_STREAM_PAUSED);
    s_state = AUDIO_STREAM_BUFFERING; // Decoder enters refill after the pause request.
    assert(audio_stream_state() == AUDIO_STREAM_PAUSED);
    eva_toggle_music();
    assert(!ui.paused && audio_stream_state() == AUDIO_STREAM_BUFFERING);
    s_state = AUDIO_STREAM_PLAYING;
    // A pause and EOF can arrive in either order before the next UI tick.
    for (unsigned first = 0; first < 2; ++first) {
        if (first) eva_toggle_music();
        finish_decoder(AUDIO_STREAM_STOPPED);
        if (!first) eva_toggle_music();
        eva_music_tick();
        assert(ui.page == PLAYER && ui.paused && pending == NONE);
        eva_toggle_music();
        eva_music_tick();
        assert(!ui.paused && ui.page == WAITING && pending == NEXT);
        pending = NONE;
        ui.page = PLAYER;
        assert(play(REPLAY) == ESP_OK && order.current == 7);
    }
    // A failed decoder must offer replay even if a pause was pending in settings.
    eva_toggle_music();
    s_state = AUDIO_STREAM_ERROR;
    assert(audio_stream_state() == AUDIO_STREAM_ERROR && audio_stream_is_active());
    assert(audio_stream_resume() == ESP_ERR_INVALID_STATE);
    finish_decoder(AUDIO_STREAM_ERROR);
    ui.page = SETTINGS;
    eva_music_tick();
    assert(ui.page == SETTINGS && pending == NONE);
    ui.page = PLAYER;
    eva_music_tick();
    assert(ui.page == NOTICE && ui.retry == REPLAY && !ui.paused && !ui.playing && pending == NONE);
    ui.page = PLAYER;
    assert(play(REPLAY) == ESP_OK && order.current == 7);
    if (!platform_id) {
        ui.requested_list_offset = 20;
        assert(lists() == ESP_OK && ui.list_offset == 20 && ids[0] == 143);
        assert(!ui.track_count && ui.active_list == EVA_PLAYING_SLOT && ids[ui.active_list] == 123);
        ui.requested_list_offset = 40;
        assert(lists() == ESP_ERR_TIMEOUT && ui.list_offset == 20);
        ui.requested_list_offset = 60;
        assert(lists() == ESP_ERR_INVALID_RESPONSE && ui.list_offset == 20);
        assert(play(NEXT) == ESP_OK && order.current == 8 && ui.active_list == EVA_PLAYING_SLOT);
        ui.requested_list_offset = 0;
        assert(lists() == ESP_OK && ui.active_list == 0);
        assert(play(PREVIOUS) == ESP_OK && order.current == 7);
    }
    first_error = true;
    assert(play(NEXT) != ESP_OK && order.current == 7 && !ui.playing && target == 8);
    first_error = false;
    assert(play(NEXT) == ESP_OK && order.current == 8 && ui.offset == 8);
    assert(switch_mode() == ESP_OK && ui.shuffle);
    assert(read_page(0, 0, false, &cached) == ESP_OK && cached->items[0].id == 0);
    retry = 1;
    assert(read_page(0, 8, false, &cached) == ESP_OK && cached->items[0].id == 8 && retry == 1);
    assert(read_page(0, 0, false, &cached) == ESP_OK && cached->items[0].id == 0 && retry == 1);
    assert(read_page(0, 8, true, &cached) == ESP_OK && !retry && !previous_page.data);
    unavailable = true;
    assert(play(NEXT) == NETEASE_DIRECT_ERR_UNAVAILABLE && order.current == 8);
    unsigned failed_target = target;
    unavailable = false;
    assert(play(NEXT) == ESP_OK && order.current == failed_target && failed_target != 8);
    assert(play(PREVIOUS) == ESP_OK && order.current == 8);
    finish_decoder(AUDIO_STREAM_ERROR);
    eva_music_tick();
    assert(ui.page == NOTICE && play(ui.retry) == ESP_OK);
    assert(play(NEXT) == ESP_OK && order.current == failed_target);
    assert(play(PREVIOUS) == ESP_OK && order.current == 8);
    now_us += 25000000;
    total++;
    assert(play(NEXT) == EVA_LIST_CHANGED && audio_stream_is_active());
    total--;
    cancelled = true;
    assert(play(NEXT) != ESP_OK && audio_stream_is_active() && ui.playing);
    cancelled = false;
    ui.page = PLAYER;
    fail_write = true;
    assert(switch_mode() != ESP_OK && ui.shuffle);
    fail_write = false;
    ui.page = SETTINGS;
    ui.editing = true;
    finish_decoder(AUDIO_STREAM_STOPPED);
    eva_music_tick();
    assert(ui.page == SETTINGS && !pending);
    ui.page = PLAYER;
    ui.editing = false;
    reject_job = true;
    eva_music_tick();
    assert(pending == NONE && armed && ui.page == PLAYER);
    reject_job = false;
    eva_music_tick();
    assert(pending == NEXT && ui.page == WAITING && !armed);
    clear_song();
    drop_page(&current_page);
    drop_page(&previous_page);
    music_playback_order_clear(&order);
}
static void natural_shuffle_flow(void) {
    ui = (eva_ui_t){.page = PLAYER, .active_list = -1, .track_index = 4};
    pending = NONE;
    ids[0] = 123;
    assert(play(PLAY) == ESP_OK && ui.active_track == 4 && !ui.shuffle);
    assert(switch_mode() == ESP_OK && ui.shuffle && order.current == 4 && audio_stream_is_active());
    assert(total == 17);
    unsigned seen = 1U << 4;
    for (unsigned i = 1; i <= total * 2; i++) {
        unsigned previous = ui.active_track;
        now_us += 300000000; // Both metadata pages have expired by EOF.
        finish_decoder(AUDIO_STREAM_STOPPED);
        eva_music_tick();
        assert(ui.page == WAITING && pending == NEXT && !armed);
        pending = NONE;
        if (i == total) {
            // A failed first frame at rollover must keep the same selection for retry.
            first_error = true;
            assert(play(NEXT) != ESP_OK && order.current == previous);
            first_error = false;
            assert(order.pending && order.selection.index == target);
        }
        assert(play(NEXT) == ESP_OK && armed && ui.playing && !ui.paused);
        ui.page = PLAYER;
        unsigned current = ui.active_track;
        assert(current < total && current != previous && current == order.current);
        if (i % total == 0) {
            assert(seen == (1U << total) - 1);
            seen = 0;
            assert(play(PREVIOUS) == ESP_OK && ui.active_track == previous);
            assert(play(NEXT) == ESP_OK && ui.active_track == current);
        }
        assert(!(seen & (1U << current)));
        seen |= 1U << current;
    }
    assert(switch_mode() == ESP_OK && !ui.shuffle && order.current == ui.active_track);
    unsigned next = (order.current + 1) % total;
    finish_decoder(AUDIO_STREAM_STOPPED);
    eva_music_tick();
    assert(pending == NEXT);
    pending = NONE;
    assert(play(NEXT) == ESP_OK && ui.active_track == next);
    audio_stream_stop();
    clear_song();
    drop_page(&current_page);
    drop_page(&previous_page);
    music_playback_order_clear(&order);
}
static void favorites_flow(void) {
    ui = (eva_ui_t){.page = FM};
    strcpy(ui.station.url, "https://example.invalid/live");
    strcpy(ui.station.name, "测试台");
    for (int i = 0; i < 25; i++) {
        snprintf(ui.station.uuid, 37, "00000000-0000-0000-0000-%012d", i);
        assert(eva_favorite(true) == (i < 24));
        assert(update(2, true) == ESP_OK);
    }
    ui = (eva_ui_t){0};
    eva_saved_list(2);
    assert(ui.more && ui.station_count == 6);
    ui.page_no = 1;
    eva_saved_list(2);
    assert(!ui.more && ui.station_count == 6);
    ui.page_no = 3;
    eva_saved_list(1);
    assert(!ui.more && ui.station_count == 6);
    ui.station = ui.stations[5];
    assert(eva_saved() && eva_favorite(true));
    fail_write = true;
    assert(!eva_favorite(false) && eva_saved());
    fail_write = false;
    fail_read = true;
    assert(!eva_favorite(false));
    fail_read = false;
    assert(eva_saved() && eva_favorite(false) && !eva_saved());
    eva_saved_list(1);
    assert(ui.station_count == 5);
    store[2 + store[0][1]][0] = 0;
    ui.page_no = 0;
    eva_saved_list(1);
    assert(ui.station_count == 6 && ui.more);
    store[0][0] = 255;
    assert(!eva_favorite(true) && store[0][0] == 255);
}
static void radio_flow(void) {
    memset(lengths, 0, sizeof(lengths));
    pending = NONE;
    ui = (eva_ui_t){.page = STATIONS, .station_count = 2, .more = true};
    for (int i = 0; i < 2; i++) {
        snprintf(ui.stations[i].uuid, 37, "00000000-0000-0000-0000-%012d", i);
        strcpy(ui.stations[i].url, "https://example.invalid/a");
        strcpy(ui.stations[i].name, "测试台");
        strcpy(ui.stations[i].city, "南通");
    }
    eva_station_play(0);
    eva_station_pause();
    eva_saved_list(1);
    assert(!ui.station_count && ui.paused);
    eva_station_play(1);
    assert(!ui.paused && ui.on_air_index == 1 && ui.on_air_count == 2);
    radio_busy = true;
    eva_fm_tick();
    assert(requested);
    radio_busy = false;
    eva_fm_tick();
    assert(!requested);
    eva_station_play(2);
    assert(pending == LOOKUP && ui.auto_tune == 1 && ui.page == WAITING);
    assert(eva_find_stations(LOOKUP) == ESP_OK && ui.station_count == 1);
    pending = NONE;
    ui.auto_tune = 0;
    eva_station_play(0);
    eva_fm_tick();
    assert(eva_favorite(true));
    radio_status = EVA_RADIO_FAILED;
    eva_fm_tick();
    assert(ui.retry == REPAIR);
    ui.page = WAITING;
    assert(eva_find_stations(REPAIR) == ESP_OK);
    eva_station_play(ui.station_index);
    eva_fm_tick();
    assert(repairing && !strcmp(ui.station.url, "https://example.invalid/new"));
    ui.page_no = 0;
    eva_saved_list(1);
    assert(strstr(ui.stations[0].url, "/next"));
    radio_status = EVA_RADIO_PLAYING;
    eva_fm_tick();
    eva_saved_list(1);
    assert(strstr(ui.stations[0].url, "/new") && !repairing);
    recorded = false;
    fail_write = true;
    eva_fm_tick();
    assert(!strcmp(ui.hint, "最近收听未保存"));
    fail_write = false;
}
int main(void) {
    prepared_shuffle_flow();
    music_flow();
    for (unsigned seed = 1; seed <= 32; ++seed) {
        srand(seed);
        natural_shuffle_flow();
    }
    platform_id = 1;
    music_flow();
    for (unsigned seed = 1; seed <= 32; ++seed) {
        srand(seed);
        natural_shuffle_flow();
    }
    favorites_flow();
    radio_flow();
}
