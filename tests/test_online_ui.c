#include "eva_online.h"
#include "eva_paint.h"
#include <stdio.h>
#include <assert.h>
#include <string.h>
static eva_action_t pending;
static bool connected = true, favorite;
static bool save_error;
static int saves;
static uint16_t frame[320][240];
static void output(int y, const uint16_t *p) { memcpy(frame[y], p, 4800); }
static void shot(const char *path) {
    eva_present(eva_draw, output);
    FILE *f = fopen(path, "wb");
    assert(f);
    assert(fwrite(frame, 1, sizeof(frame), f) == sizeof(frame));
    fclose(f);
}
void eva_brightness(int x) {}
bool eva_store(void) {
    saves++;
    return !save_error;
}
void eva_clock_text(char *out, int cap) { strcpy(out, "12:34"); }
const char *eva_version(void) { return "2.0.0-dev"; }
void eva_nerv(void) {}
bool eva_connected(void) { return connected; }
int eva_rssi(void) { return -45; }
void eva_services_tick(void) {}
bool eva_job(eva_action_t a) {
    assert(!pending);
    pending = a;
    return true;
}
bool eva_job_active(void) { return pending != NONE; }
void eva_cancel(void) { pending = NONE; }
void eva_change_volume(void) {}
void eva_toggle_music(void) { ui.paused = !ui.paused; }
void eva_station_play(int index) {
    ui.on_air_index = ui.station_index = index;
    ui.on_air_count = ui.station_count;
    ui.station = ui.stations[index];
    ui.playing = ui.radio = true;
    eva_goto(FM, 0);
}
void eva_station_pause(void) { ui.paused = !ui.paused; }
bool eva_saved(void) { return favorite; }
bool eva_favorite(bool add) {
    favorite = add;
    return true;
}
void eva_saved_list(int src) {
    ui.source = src;
    ui.station_count = 0;
}
static void done(eva_action_t a, bool ok) {
    assert(pending == a);
    pending = NONE;
    eva_complete(a, ok, ok ? "" : "HTTP 503");
}
static void compare(int y, const uint16_t *pixels) { assert(memcmp(frame[y], pixels, 4800) == 0); }
static uint32_t verify_partial(bool input) {
    uint32_t mask = eva_dirty(input);
    if (mask)
        eva_present_mask(mask, eva_draw, output);
    eva_invalidate();
    eva_present(eva_draw, compare);
    return mask;
}
static void key(int k, int e) {
    eva_key(k, e);
    verify_partial(true);
}
#define OK key(2, 1)
#define BACK key(2, 2)
#define HOLD key(2, 3)
#define DOWN key(1, 1)
#define UP key(0, 1)
// 固定种子混合按键、取消及任务成功/失败，覆盖手工路径之外的页面组合。
static void exercise_keys(void) {
    unsigned seed = 103;
    eva_ui_init();
    pending = NONE;
    for (int i = 0; i < 50000; i++) {
        seed = seed * 1664525u + 1013904223u;
        eva_tick(ui.now + 31);
        if (pending && (seed >> 29)) {
            bool success = !!(seed & 0x4000);
            if (success) {
                if (pending == OPEN || pending == QR || pending == LISTS)
                    ui.list_count = 3;
                if (pending == TRACKS) {
                    ui.track_count = 8;
                    ui.more_tracks = ui.offset < 24;
                }
                if (pending == PLAY || pending == NEXT || pending == PREVIOUS) {
                    ui.playing = true;
                    ui.active_list = ui.list_index;
                    ui.active_track = ui.offset + ui.track_index;
                }
                if (pending == SCAN)
                    ui.ssid_count = 2;
                if (pending == LOOKUP)
                    ui.station_count = 4;
            }
            done(pending, success);
        } else {
            unsigned choice = seed >> 28;
            eva_key(choice < 4   ? BSP_BTN_UP
                    : choice < 8 ? BSP_BTN_DOWN
                                 : BSP_BTN_OK,
                    choice == 15   ? BSP_BTN_LONG
                    : choice >= 13 ? BSP_BTN_DOUBLE
                                   : BSP_BTN_CLICK);
        }
        assert(ui.home >= 0 && ui.home < 3 && ui.focus >= 0 && ui.focus < 30);
        assert(!ui.editing || (ui.page == SETTINGS && ui.edit >= 4 && ui.edit <= 7));
        if (ui.page == STATIONS && ui.source == 0)
            assert(ui.city_index >= 0 && ui.city_index < ui.city_count && ui.cities[ui.city_index]);
        assert(ui.list_index >= 0 && ui.list_index < 20 && ui.offset <= 24);
        if (!(i % 47))
            eva_present(eva_draw, output);
    }
}
static void edge_cases(void) {
    pending = NONE;
    connected = true;
    eva_ui_init();
    eva_goto(PLAYER, 0);
    ui.playing = true;
    verify_partial(false);
    assert(!verify_partial(false));
    ui.elapsed++;
    ui.duration = 180;
    assert(__builtin_popcount(verify_partial(false)) == 4);
    strcpy(ui.lyrics[1], "一二三四五六七八九十一二三四五六七八九十");
    verify_partial(false);
    assert(!(eva_scroll_tiles() & (0x7fu << 19)));
    ui.lyric_at = ui.now = 300;
    strcpy(ui.leaving_lyric, "上一句");
    for (int tick = 0; tick <= 240; tick += 20) {
        ui.now = 300 + tick;
        verify_partial(false);
    }
    ui.now += 1300;
    verify_partial(false);
    HOLD;
    DOWN;
    DOWN;
    OK;
    assert(ui.page == ORDER);
    HOLD;
    assert(ui.page == SETTINGS);
    BACK;
    assert(ui.page == PLAYER);
    key(0, BSP_BTN_LONG);
    int previous = saves;
    HOLD;
    OK;
    assert(saves > previous && !ui.popup);
    done(STOP, true);
    save_error = true;
    OK;
    assert(ui.page == PLATFORM && ui.hint[0]);
    BACK;
    assert(ui.page == HOME);
    verify_partial(false);
    eva_tick(ui.now + 2600);
    assert(!ui.hint[0] && verify_partial(false));
    save_error = false;
    OK;
    DOWN;
    DOWN;
    DOWN;
    OK;
    assert(ui.page == ACCOUNT && ui.account_qq);
    BACK;
    assert(ui.page == PLATFORM && ui.focus == 3);
    eva_notice("one", "test", PLATFORM, OPEN);
    eva_notice("two", "test", NOTICE, NONE);
    BACK;
    assert(ui.page == PLATFORM);
    eva_notice("one", "test", PLATFORM, OPEN);
    connected = false;
    OK;
    assert(ui.page == NETWORK && pending == NONE);
    connected = true;
}
int main(void) {
    eva_ui_init();
    ui.battery = 85;
    assert(ui.page == HOME && !ui.playing);
    shot("build_online/home.raw");
    UP;
    assert(ui.home == 2);
    DOWN;
    assert(ui.home == 0);
    OK;
    assert(ui.page == PLATFORM);
    OK;
    done(OPEN, false);
    assert(ui.page == NOTICE);
    OK;
    ui.list_count = 1;
    strcpy(ui.lists[0], "我喜欢的音乐");
    done(OPEN, true);
    assert(ui.page == LIBRARY);
    ui.list_count = EVA_LIST_PAGE_SIZE;
    ui.limited = true;
    UP;
    UP;
    UP;
    OK;
    assert(pending == LISTS && ui.requested_list_offset == 20);
    done(LISTS, false);
    BACK;
    assert(ui.page == LIBRARY && !ui.list_offset && ui.focus == 20);
    OK;
    ui.list_offset = 20;
    ui.list_count = 7;
    ui.limited = false;
    done(LISTS, true);
    UP;
    UP;
    UP;
    assert(ui.focus == 7);
    OK;
    assert(pending == LISTS && ui.requested_list_offset == 0);
    ui.list_offset = 0;
    ui.list_count = 1;
    done(LISTS, true);
    OK;
    ui.track_count = 2;
    ui.total = 2;
    strcpy(ui.tracks[0], "夜間飛行");
    done(TRACKS, true);
    assert(ui.page == SONGS);
    OK;
    strcpy(ui.song, "夜間飛行");
    strcpy(ui.artist, "林间航线");
    ui.duration = 248;
    ui.elapsed = 86;
    strcpy(ui.lyrics[0], "远处的 lights 渐渐亮起");
    strcpy(ui.lyrics[1], "从夜色里升起");
    strcpy(ui.lyrics[2], "沿着风的方向");
    static uint16_t cover[60][60];
    for (int y = 0; y < 60; y++)
        for (int x = 0; x < 60; x++) {
            int dx = x - 37, dy = y - 23;
            cover[y][x] = y > 49 - x / 4            ? 0x1084
                          : y > 35 + x / 6          ? 0x292a
                          : dx * dx + dy * dy < 144 ? EVA_ORANGE
                                                    : 0x1810 + y * 0x800;
        }
    ui.cover = (const uint8_t *)cover;
    ui.playing = true;
    done(PLAY, true);
    assert(ui.page == PLAYER);
    shot("build_online/play.raw");
    uint16_t album[13][60];
    for (int y = 0; y < 13; y++)
        memcpy(album[y], &frame[161 + y][15], sizeof(album[y]));
    ui.artist_photo = true;
    ui.qq = true;
    shot("build_online/artist.raw");
    int changed = 0, ink = 0;
    for (int y = 0; y < 13; y++)
        for (int x = 0; x < 60; x++) {
            changed += frame[161+y][15+x] != album[y][x];
            ink += frame[161+y][15+x] != 0;
        }
    assert(changed > 300 && ink > 30 && ink < 500);
    ui.qq = ui.artist_photo = false;
    strcpy(ui.leaving_lyric, ui.lyrics[0]);
    strcpy(ui.lyrics[0], "从夜色里升起");
    strcpy(ui.lyrics[1], "沿着风的方向");
    strcpy(ui.lyrics[2], "灯火在远方闪烁");
    ui.lyric_at = 1000;
    ui.now = 1108;
    shot("build_online/lyric_mid.raw");
    ui.now = 1216;
    shot("build_online/lyric_next.raw");
    ui.lyric_at = ui.now = 0;
    OK;
    assert(ui.paused);
    OK;
    assert(!ui.paused);
    key(0, 3);
    assert(ui.volume == 75);
    eva_tick(240);
    key(0, 4);
    assert(ui.volume == 80);
    key(0, 5);
    eva_tick(2200);
    assert(!ui.popup && saves);
    BACK;
    assert(ui.page == SONGS);
    BACK;
    assert(ui.page == LIBRARY);
    HOLD;
    assert(ui.page == SETTINGS);
    OK;
    done(STOP, true);
    assert(ui.page == HOME && !ui.playing);
    DOWN;
    OK;
    assert(ui.page == RADIO_MENU);
    OK;
    assert(ui.page == LETTERS);
    for (int i = 0; i < 18; i++) {
        DOWN;
    }
    OK;
    while (ui.focus != 25) {
        DOWN;
    }
    OK;
    while (ui.focus != 27) {
        DOWN;
    }
    OK;
    assert(ui.page == CITIES && ui.city_count == 5);
    shot("build_online/cities.raw");
    OK;
    ui.station_count = 1;
    strcpy(ui.stations[0].name, "城市广播");
    done(LOOKUP, true);
    assert(ui.page == STATIONS);
    OK;
    assert(ui.page == FM);
    strcpy(ui.station.city, "深圳");
    strcpy(ui.detail, "正在直播");
    shot("build_online/fm.raw");
    key(0, 2);
    assert(favorite);
    key(0, 2);
    assert(ui.page == REMOVE_FAV);
    OK;
    assert(!favorite);
    BACK;
    assert(ui.page == RADIO_MENU);
    HOLD;
    OK;
    done(STOP, true);
    DOWN;
    OK;
    assert(ui.page == SETTINGS);
    DOWN;
    shot("build_online/settings.raw");
    OK;
    DOWN;
    OK;
    assert(ui.settings.brightness == 90);
    ui.settings.screen_off_seconds = 15;
    eva_tick(ui.now + 15000);
    assert(ui.sleep);
    key(2, 0);
    OK;
    assert(!ui.sleep && ui.page == SETTINGS && !ui.editing);
    for (int i = 0; i < 4; i++) {
        DOWN;
    }
    OK;
    assert(ui.page == NETWORK);
    OK;
    ui.ssid_count = 1;
    strcpy(ui.aps[0].name, "TEST");
    done(SCAN, true);
    OK;
    assert(ui.page == PASSWORD);
    shot("build_online/password.raw");
    for (int i = 0; i < 8; i++) {
        OK;
    }
    while (ui.focus != 29) {
        DOWN;
    }
    OK;
    assert(pending == JOIN);
    done(JOIN, true);
    assert(ui.page == NETWORK || ui.page == NOTICE);
    OK;
    done(CHECK, true);
    assert(ui.page == DIAGNOSTICS);
    BACK;
    DOWN;
    DOWN;
    DOWN;
    assert(ui.focus == 1);
    OK;
    done(AP, true);
    assert(ui.page == HOTSPOT);
    BACK;
    done(AP_CLOSE, true);
    BACK;
    assert(ui.page == SETTINGS);
    OK;
    assert(ui.page == NETWORK);
    BACK;
    HOLD;
    assert(ui.page == HOME);
    DOWN;
    OK;
    DOWN;
    OK;
    assert(ui.qq);
    done(OPEN, true);
    OK;
    ui.more_tracks = true;
    done(TRACKS, true);
    DOWN;
    DOWN;
    OK;
    assert(pending == TRACKS);
    done(TRACKS, false);
    BACK;
    assert(ui.page == SONGS && ui.offset == 0);
    HOLD;
    OK;
    done(STOP, true);
    assert(ui.page == HOME);
    connected = false;
    OK;
    OK;
    assert(ui.page == NOTICE);
    OK;
    assert(ui.page == NETWORK);
    connected = true;
    BACK;
    HOLD;
    assert(ui.page == PLATFORM);
    OK;
    BACK;
    assert(ui.page == PLATFORM && !pending);
    ui.page = PLAYER;
    ui.playing = true;
    ui.active_list = 0;
    ui.list_index = 0;
    ui.active_track = 12;
    ui.offset = 0;
    BACK;
    assert(pending == TRACKS);
    done(TRACKS, true);
    assert(ui.offset == 8);
    ui.page = PLAYER;
    ui.playing = true;
    DOWN;
    ui.playing = false;
    done(NEXT, false);
    BACK;
    assert(ui.page == SONGS);
    eva_notice("暂无播放权限", "请选择其他歌曲", SONGS, NONE);
    ui.select_other = true;
    OK;
    assert(ui.page == SONGS);
    BACK;
    DOWN;
    OK;
    assert(ui.page == ORDER);
    DOWN;
    OK;
    done(TOGGLE_ORDER, false);
    assert(ui.page == NOTICE && !ui.shuffle);
    OK;
    ui.shuffle = true;
    done(TOGGLE_ORDER, true);
    assert(ui.page == LIBRARY);
    DOWN;
    DOWN;
    OK;
    assert(ui.page == ACCOUNT);
    DOWN;
    OK;
    assert(ui.page == LOGOUT);
    BACK;
    assert(ui.page == ACCOUNT && ui.focus == 1);
    OK;
    OK;
    done(SIGN_OUT, true);
    assert(ui.page == PLATFORM && !ui.logged);
    OK;
    static uint8_t qr[21 * 3];
    ui.qr_size = 21;
    ui.qr_bits = qr;
    eva_goto(LOGIN, 0);
    eva_present(eva_draw, output);
    ui.qr_scanned = true;
    eva_present(eva_draw, output);
    HOLD;
    assert(!pending && ui.page == SETTINGS);
    HOLD;
    assert(ui.page == PLATFORM);
    OK;
    HOLD;
    assert(ui.page == SETTINGS && !pending);
    UP;
    OK;
    assert(ui.page == HELP);
    OK;
    OK;
    OK;
    assert(ui.page == SETTINGS);
    UP;
    OK;
    assert(ui.page == VERSION);
    BACK;
    UP;
    OK;
    assert(ui.page == DEVICE);
    BACK;
    BACK;
    assert(ui.page == PLATFORM);
    BACK;
    assert(ui.page == HOME);
    ui.settings.screen_off_seconds = 15;
    eva_tick(ui.now + 15000);
    int before = ui.home;
    key(1, 0);
    key(1, 3);
    key(1, 4);
    key(1, 5);
    assert(!ui.suppress && !ui.sleep && ui.home == before);
    DOWN;
    assert(ui.home == (before + 1) % 3);
    edge_cases();
    exercise_keys();
    puts("OK: online navigation, music, radio, settings, sleep, Wi-Fi, 50000 mixed events");
}
