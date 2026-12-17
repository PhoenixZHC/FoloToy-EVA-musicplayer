#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "eva_directory.h"
#include "eva_settings.h"
#include "bsp_button.h"

// 保留一个额外位置给浏览其他页时仍在播放的歌单。
enum { EVA_LIST_PAGE_SIZE = 20, EVA_PLAYING_SLOT = EVA_LIST_PAGE_SIZE };

typedef enum {
    HOME,
    PLATFORM,
    LOGIN,
    LIBRARY,
    SONGS,
    PLAYER,
    ORDER,
    ACCOUNT,
    LOGOUT,
    RADIO_MENU,
    LETTERS,
    CITIES,
    STATIONS,
    FM,
    REMOVE_FAV,
    SETTINGS,
    DEVICE,
    VERSION,
    HELP,
    NETWORK,
    SSIDS,
    PASSWORD,
    HOTSPOT,
    DIAGNOSTICS,
    WAITING,
    NOTICE
} eva_page_t;
typedef enum {
    NONE,
    OPEN,
    QR,
    LISTS,
    TRACKS,
    PLAY,
    REPLAY,
    NEXT,
    PREVIOUS,
    TOGGLE_ORDER,
    SIGN_OUT,
    LOOKUP,
    REPAIR,
    SCAN,
    JOIN,
    AP,
    AP_CLOSE,
    CHECK,
    STOP
} eva_action_t;
typedef struct {
    char name[33];
    bool open;
} eva_ap_t;
typedef struct {
    eva_page_t page, parent, after_error;
    eva_action_t retry;
    int focus, home, battery, volume, edit, menu_count;
    eva_settings_t settings, backup;
    unsigned activity, volume_at, changed, now, hold_at;
    int slide;
    bool sleep, suppress, popup, editing, playing, paused, shuffle, logged, qq, radio;
    char message[96], detail[96], word[12], password[64], ssid[33], ap_name[33];
    int keyboard, help, ssid_count, checks[4];
    int business[2][4], diag_page;
    bool clock_ready;
    unsigned hint_at;
    char hint[64];
    eva_ap_t aps[16];
    const eva_place_t *cities[24];
    int city_count, city_index, source, page_no, station_index, station_count;
    bool more, remembered;
    int on_air_index, on_air_count, auto_tune;
    eva_station_t stations[6], station;
    int list_count, list_index, track_count, track_index;
    unsigned list_offset, requested_list_offset;
    unsigned lyric_at;
    char leaving_lyric[100];
    unsigned offset, total, elapsed, duration, shown_offset;
    int shown_list, shown_radio_page;
    char ap_password[10];
    bool buffering, select_other, switching;
    uint64_t shown_revision;
    bool partial_library, account_qq;
    bool more_tracks, limited;
    char lists[EVA_LIST_PAGE_SIZE + 1][64], tracks[8][64], artist[96], song[64], lyrics[3][100];
    int list_sizes[EVA_LIST_PAGE_SIZE];
    int active_list;
    unsigned active_track;
    const uint8_t *cover;
    bool artist_photo;
    int qr_size;
    const uint8_t *qr_bits;
    bool qr_scanned;
} eva_ui_t;

enum { EVA_LIST_CHANGED = 0x7f01, EVA_QUEUE_LIMIT, EVA_WIFI_UNSAVED };
extern eva_ui_t ui;
void eva_ui_init(void);
void eva_key(bsp_btn_t key, bsp_btn_ev_t event);
void eva_draw(void);
uint32_t eva_dirty(bool input);
void eva_tick(unsigned now);
void eva_goto(eva_page_t page, int focus);
void eva_hint(const char *text);
void eva_notice(const char *message, const char *detail, eva_page_t back, eva_action_t retry);
void eva_complete(eva_action_t action, bool success, const char *error);
bool eva_job(eva_action_t action);
bool eva_connected(void);
int eva_rssi(void);
bool eva_store(void);
void eva_brightness(int level);
void eva_cancel(void);
void eva_change_volume(void);
void eva_toggle_music(void);
void eva_station_play(int index);
void eva_station_pause(void);
bool eva_saved(void);
bool eva_favorite(bool add);
void eva_saved_list(int source);
void eva_services_tick(void);
bool eva_job_active(void);
void eva_services_init(void);
void eva_clock_text(char *out, int cap);
const char *eva_version(void);
void eva_nerv(void);
