#include "eva_online.h"
#include "eva_paint.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
eva_ui_t ui;
typedef struct {
    eva_page_t page;
    int focus;
    bool account;
} return_point_t;
static return_point_t history[6];
static unsigned depth;
static int back_focus;
static const char *const charset[] = {"abcdefghijklmnopqrstuvwxyz", "ABCDEFGHIJKLMNOPQRSTUVWXYZ",
                                      "0123456789!@#$%&*-_+=.?/()", " ~\x60^|\\{}[]<>:;\"',"};
static const char *const items[] = {"返回主页", "返回播放", "播放模式", "音乐账号", "亮度", "自动熄屏",
                                    "屏保开关", "屏保亮度", "网络设置", "设备状态", "版本", "操作说明"};
static int setting(int i) {
    if (!i)
        return 0;
    if (!ui.playing)
        return i + 3;
    return ui.radio && i > 1 ? i + 2 : i;
}
static bool next_lists(void) {
    return !ui.qq && ui.limited && ui.list_count && ui.list_offset <= UINT32_MAX - EVA_LIST_PAGE_SIZE;
}
static int library_settings(void) {
    return ui.list_count + next_lists() + (ui.list_offset != 0);
}
static int list_size(void) {
    switch (ui.page) {
    case PLATFORM:
        return 5;
    case ACCOUNT:
        return 4;
    case ORDER:
        return 2;
    case RADIO_MENU:
        return ui.playing ? 4 : 3;
    case SETTINGS:
        return ui.playing ? (ui.radio ? 10 : 12) : 9;
    case NETWORK:
        return 4;
    case LIBRARY:
        return library_settings() + 2;
    case SONGS:
        return ui.track_count + (ui.offset > 0) + ui.more_tracks;
    case CITIES:
        return ui.city_count;
    case STATIONS:
        return ui.station_count + ui.more + (ui.page_no > 0);
    case SSIDS:
        return ui.ssid_count + 1;
    case LETTERS:
        return 29;
    case PASSWORD:
        return 30;
    case HELP:
        return 3;
    default:
        return 0;
    }
}
static int lyric_shift(void) {
    unsigned age = ui.now - ui.lyric_at;
    return ui.lyric_at && age < 216 ? 18 - (int)(age / 12) : 0;
}
static unsigned revision;
void eva_goto(eva_page_t p, int focus) {
    revision++;
    if (p == NETWORK || p == HOME || p == SSIDS)
        memset(ui.password, 0, sizeof(ui.password));
    if (p == FM || p == RADIO_MENU || p == HOME || p == CITIES)
        ui.auto_tune = 0;
    if (p == HOME || p == PLATFORM || p == PLAYER || p == FM || p == LIBRARY || p == SONGS ||
        p == RADIO_MENU)
        depth = 0;
    ui.page = p;
    ui.changed = ui.now;
    ui.focus = focus;
    int n = list_size();
    if (focus < 0 || focus >= n)
        ui.focus = 0;
    ui.slide = 0;
}
void eva_ui_init(void) {
    memset(&ui, 0, sizeof(ui));
    ui.volume = 70;
    ui.battery = -1;
    ui.active_list = -1;
    eva_settings_defaults(&ui.settings);
    eva_goto(HOME, 0);
}
void eva_hint(const char *text) {
    snprintf(ui.hint, sizeof(ui.hint), "%s", text);
    ui.hint_at = ui.now;
}
static void push_page(eva_page_t page, int focus) {
    for (unsigned i = 0; i < depth; i++) {
        if (history[i].page == page) {
            depth = i;
            ui.account_qq = history[i].account;
            eva_goto(page, history[i].focus);
            return;
        }
    }
    if (depth >= sizeof(history) / sizeof(history[0])) {
        eva_hint("请先返回上一级");
        return;
    }
    history[depth++] = (return_point_t){ui.page, ui.focus, ui.account_qq};
    eva_goto(page, focus);
}
static void pop_page(void) {
    if (!depth) {
        eva_goto(ui.playing ? (ui.radio ? FM : PLAYER) : HOME, 0);
        return;
    }
    return_point_t p = history[--depth];
    ui.account_qq = p.account;
    eva_goto(p.page, p.focus);
}
void eva_notice(const char *message, const char *detail, eva_page_t back, eva_action_t retry) {
    ui.select_other = false;
    snprintf(ui.message, sizeof(ui.message), "%s", message);
    snprintf(ui.detail, sizeof(ui.detail), "%s", detail);
    if (back == NOTICE)
        back = ui.after_error;
    if (back == WAITING)
        back = ui.parent;
    ui.after_error = back == NOTICE || back == WAITING ? HOME : back;
    ui.retry = retry;
    eva_goto(NOTICE, 0);
}
static const char *job_title(eva_action_t a) {
    static const char *const names[] = {"",         "登录账号", "获取二维码", "获取歌单", "获取歌曲",
                                        "开始播放", "重试歌曲", "下一首",     "上一首",   "播放模式",
                                        "退出账号", "查找电台", "更新地址",   "扫描网络", "连接网络",
                                        "启动热点", "关闭热点", "网络检测",   "停止播放"};
    return names[a];
}
static void request(eva_action_t a) {
    if (ui.page != NOTICE && ui.page != WAITING) {
        ui.parent = ui.page;
        back_focus = ui.focus;
    }
    if (a == NEXT || a == PREVIOUS)
        ui.parent = SONGS;
    if (eva_job_active() || !eva_job(a)) {
        eva_notice("上个操作尚未结束", "请稍后重试", ui.parent, a);
        return;
    }
    ui.retry = a;
    if (a == CHECK)
        ui.diag_page = 0;
    eva_goto(a == CHECK ? DIAGNOSTICS : WAITING, 0);
}
void eva_complete(eva_action_t a, bool success, const char *err) {
    if (!success) {
        char title[96];
        snprintf(title, sizeof(title), "%s失败", job_title(a));
        eva_notice(title, err, ui.parent, a);
        return;
    }
    switch (a) {
    case OPEN:
    case QR:
    case LISTS:
        ui.logged = true;
        if (!ui.list_count)
            eva_notice("没有找到歌单", "请确认登录的账号", LIBRARY, LISTS);
        else
            eva_goto(LIBRARY, ui.list_index);
        break;
    case TRACKS:
        ui.shown_offset = ui.offset;
        ui.shown_list = ui.list_index;
        if (!ui.track_count)
            eva_notice("歌单里还没有歌", "请在手机上添加歌曲", LIBRARY, TRACKS);
        else
            eva_goto(SONGS, ui.track_index);
        break;
    case PLAY:
    case REPLAY:
    case NEXT:
    case PREVIOUS:
        ui.shown_offset = ui.offset;
        ui.shown_list = ui.list_index;
        eva_goto(PLAYER, 0);
        break;
    case TOGGLE_ORDER:
        eva_goto(ui.playing ? PLAYER : LIBRARY, ui.list_index < ui.list_count ? ui.list_index : 0);
        break;
    case SIGN_OUT:
        ui.qq = ui.account_qq;
        ui.logged = false;
        eva_goto(PLATFORM, ui.qq);
        break;
    case LOOKUP:
        ui.shown_radio_page = ui.page_no;
        if (ui.auto_tune && ui.station_count) {
            int index = ui.auto_tune > 0 ? 0 : ui.station_count - 1;
            ui.auto_tune = 0;
            eva_station_play(index);
        } else if (ui.auto_tune) {
            ui.auto_tune = 0;
            eva_notice("没有兼容电台", "请返回菜单选择电台", FM, NONE);
        } else if (!ui.station_count && !ui.more && !ui.page_no)
            eva_notice("没有兼容电台", "换一个城市试试", CITIES, LOOKUP);
        else
            eva_goto(STATIONS, 0);
        break;
    case REPAIR:
        eva_station_play(ui.station_index);
        break;
    case SCAN:
        if (ui.ssid_count)
            eva_goto(SSIDS, 0);
        else
            eva_notice("没有找到 Wi-Fi", "靠近路由器后再试", NETWORK, SCAN);
        break;
    case JOIN:
        memset(ui.password, 0, sizeof(ui.password));
        eva_notice("已连接 Wi-Fi", ui.ssid, NETWORK, CHECK);
        break;
    case AP:
        eva_goto(HOTSPOT, 0);
        break;
    case AP_CLOSE:
        eva_goto(NETWORK, 1);
        break;
    case CHECK:
        eva_goto(DIAGNOSTICS, 0);
        break;
    case STOP:
        ui.retry = NONE;
        ui.playing = ui.radio = ui.logged = false;
        ui.active_list = -1;
        eva_goto(HOME, 0);
        break;
    default:
        break;
    }
}
static void save(void) {
    if (!eva_store())
        eva_hint("设置未保存，请检查存储");
}
static void enter_settings(void) { push_page(SETTINGS, 0); }
static void leave_settings(void) {
    if (ui.editing) {
        ui.editing = false;
        save();
        if (ui.page == NOTICE)
            return;
    }
    pop_page();
}
static void home(void) {
    eva_cancel();
    ui.editing = false;
    if (ui.popup)
        save();
    ui.popup = false;
    memset(ui.password, 0, sizeof(ui.password));
    if (ui.playing || ui.logged || eva_job_active() || ui.radio) {
        if (eva_job_active()) {
            ui.retry = STOP;
            eva_goto(WAITING, 0);
        } else
            request(STOP);
    } else
        eva_goto(HOME, 0);
}
static void back(void) {
    if (ui.editing) {
        ui.settings = ui.backup;
        ui.editing = false;
        eva_brightness(ui.settings.brightness);
        return;
    }
    switch (ui.page) {
    case HOME:
        return;
    case PLAYER:
        if (ui.active_list >= 0 &&
            (!ui.track_count || ui.active_list != ui.list_index || ui.offset / 8 != ui.active_track / 8)) {
            ui.list_index = ui.active_list;
            ui.offset = ui.active_track / 8 * 8;
            ui.track_index = ui.active_track % 8;
            request(TRACKS);
        } else
            eva_goto(SONGS, ui.active_list >= 0 ? ui.active_track % 8 : ui.track_index);
        break;
    case SONGS:
        eva_goto(LIBRARY, ui.list_index < ui.list_count ? ui.list_index : 0);
        break;
    case ORDER:
    case ACCOUNT:
        pop_page();
        break;
    case LOGOUT:
        eva_goto(ACCOUNT, 1);
        break;
    case FM:
        eva_goto(RADIO_MENU, 0);
        break;
    case REMOVE_FAV:
        eva_goto(FM, 0);
        break;
    case RADIO_MENU:
        if (ui.playing)
            eva_goto(FM, 0);
        else
            home();
        break;
    case STATIONS:
        eva_goto(ui.source ? RADIO_MENU : CITIES, ui.source ? ui.source : ui.city_index);
        break;
    case CITIES:
        eva_goto(LETTERS, 27);
        break;
    case LETTERS:
        eva_goto(RADIO_MENU, 0);
        break;
    case DEVICE:
    case VERSION:
    case HELP:
    case NETWORK:
        pop_page();
        break;
    case SSIDS:
        eva_goto(NETWORK, 0);
        break;
    case PASSWORD:
        memset(ui.password, 0, sizeof(ui.password));
        eva_goto(SSIDS, 0);
        break;
    case HOTSPOT:
        request(AP_CLOSE);
        ui.parent = NETWORK;
        break;
    case DIAGNOSTICS:
        eva_cancel();
        eva_goto(NETWORK, 2);
        break;
    case SETTINGS:
        leave_settings();
        break;
    case LOGIN:
        eva_cancel();
        eva_goto(PLATFORM, ui.qq);
        break;
    case WAITING:
        if (ui.retry != STOP && ui.retry != AP_CLOSE && !ui.switching) {
            eva_cancel();
            if (ui.parent == SONGS) {
                ui.offset = ui.shown_offset;
                ui.list_index = ui.shown_list;
            }
            if (ui.parent == STATIONS)
                ui.page_no = ui.shown_radio_page;
            eva_goto(ui.parent == SONGS && !ui.track_count ? LIBRARY : ui.parent, back_focus);
        }
        break;
    case NOTICE:
        if (ui.after_error == SONGS) {
            ui.offset = ui.shown_offset;
            ui.list_index = ui.shown_list;
        }
        if (ui.after_error == STATIONS)
            ui.page_no = ui.shown_radio_page;
        eva_goto(ui.after_error == SONGS && !ui.track_count ? LIBRARY : ui.after_error, back_focus);
        break;
    case LIBRARY:
        if (ui.playing)
            eva_goto(PLAYER, 0);
        else
            eva_goto(PLATFORM, ui.qq);
        break;
    default:
        home();
    }
}
static void keyboard(void) {
    bool city = ui.page == LETTERS;
    char *s = city ? ui.word : ui.password;
    size_t n = strlen(s);
    if (ui.focus < 26) {
        const char *keys = city ? charset[1] : charset[ui.keyboard];
        if ((size_t)ui.focus < strlen(keys) && n < (city ? sizeof(ui.word) - 1 : 63)) {
            s[n] = keys[ui.focus];
            s[n + 1] = 0;
        }
    } else if (city) {
        if (ui.focus == 26) {
            if (n)
                s[n - 1] = 0;
        } else if (ui.focus == 28)
            back();
        else {
            ui.city_count = eva_city_find(s, ui.cities, 24);
            if (ui.city_count > 0 && ui.city_count <= 24)
                eva_goto(CITIES, 0);
            else
                eva_notice("没有匹配城市", "请检查城市首字母", LETTERS, NONE);
        }
    } else if (ui.focus == 26)
        ui.keyboard = ui.keyboard == 0 ? 1 : 0;
    else if (ui.focus == 27)
        ui.keyboard = ui.keyboard == 2 ? 3 : 2;
    else if (ui.focus == 28) {
        if (n)
            s[n - 1] = 0;
    } else if (n < 8)
        eva_notice("密码长度不足", "请输入 8 至 63 位", PASSWORD, NONE);
    else
        request(JOIN);
}
static void setting_ok(void) {
    if (ui.editing) {
        ui.editing = false;
        save();
        return;
    }
    int i = setting(ui.focus);
    switch (i) {
    case 0:
        home();
        break;
    case 1:
        eva_goto(ui.radio ? FM : PLAYER, 0);
        break;
    case 2:
        push_page(ORDER, ui.shuffle);
        break;
    case 3:
        ui.account_qq = ui.qq;
        push_page(ACCOUNT, 0);
        break;
    case 8:
        push_page(NETWORK, 0);
        break;
    case 9:
        push_page(DEVICE, 0);
        break;
    case 10:
        push_page(VERSION, 0);
        break;
    case 11:
        push_page(HELP, 0);
        break;
    default:
        ui.edit = i;
        ui.backup = ui.settings;
        ui.editing = true;
        break;
    }
}
static void ok(void) {
    int i = ui.focus;
    switch (ui.page) {
    case HOME:
        save();
        if (ui.page == NOTICE)
            return;
        if (ui.home == 2)
            enter_settings();
        else if (!ui.home)
            eva_goto(PLATFORM, 0);
        else {
            ui.radio = true;
            ui.retry = NONE;
            eva_goto(RADIO_MENU, 0);
            ui.page_no = 0;
            eva_saved_list(2);
            if (ui.station_count && eva_connected())
                eva_station_play(0);
        }
        break;
    case PLATFORM:
        if (i == 2 || i == 3) {
            ui.account_qq = i == 3;
            push_page(ACCOUNT, 0);
            break;
        }
        if (i == 4) {
            home();
            break;
        }
        if (!eva_connected()) {
            eva_notice("Wi-Fi 未连接", "请先连接无线网络", PLATFORM, NONE);
            break;
        }
        ui.qq = i;
        ui.list_index = 0;
        request(OPEN);
        break;
    case LOGIN:
        eva_cancel();
        eva_goto(PLATFORM, ui.qq);
        break;
    case LIBRARY:
        if (i >= library_settings()) {
            ui.account_qq = ui.qq;
            push_page(i == library_settings() ? ORDER : ACCOUNT, 0);
            break;
        }
        if (i >= ui.list_count) {
            ui.requested_list_offset = next_lists() && i == ui.list_count
                ? ui.list_offset + EVA_LIST_PAGE_SIZE : ui.list_offset - EVA_LIST_PAGE_SIZE;
            request(LISTS);
            break;
        }
        ui.list_index = i;
        ui.track_index = 0;
        ui.offset = 0;
        request(TRACKS);
        break;
    case SONGS:
        if (i < ui.track_count) {
            ui.track_index = i;
            request(PLAY);
        } else {
            ui.offset += (ui.more_tracks && i == ui.track_count) ? 8 : -8;
            ui.track_index = 0;
            request(TRACKS);
        }
        break;
    case PLAYER:
        eva_toggle_music();
        break;
    case ACCOUNT:
        if (!i)
            eva_goto(PLATFORM, ui.qq);
        else if (i == 1)
            eva_goto(LOGOUT, 0);
        else if (i == 2) {
            if (!eva_connected())
                eva_notice("Wi-Fi 未连接", "请先连接无线网络", PLATFORM, NONE);
            else {
                ui.qq = ui.account_qq;
                request(QR);
                if (ui.page == WAITING)
                    ui.parent = PLATFORM;
            }
        } else
            back();
        break;
    case LOGOUT:
        request(SIGN_OUT);
        break;
    case ORDER:
        if (i == ui.shuffle)
            back();
        else
            request(TOGGLE_ORDER);
        break;
    case RADIO_MENU:
        if (i == 0) {
            ui.word[0] = 0;
            eva_goto(LETTERS, 0);
        } else if (i == 3)
            eva_goto(FM, 0);
        else {
            ui.page_no = 0;
            eva_saved_list(i);
            if (ui.page == NOTICE)
                break;
            if (ui.station_count)
                eva_goto(STATIONS, 0);
            else
                eva_notice(i == 1 ? "还没有收藏" : "暂无收听记录", "按 OK 搜索城市", RADIO_MENU, NONE);
        }
        break;
    case LETTERS:
    case PASSWORD:
        keyboard();
        break;
    case CITIES:
        ui.auto_tune = 0;
        ui.source = 0;
        ui.city_index = i;
        ui.page_no = 0;
        request(LOOKUP);
        break;
    case STATIONS:
        ui.auto_tune = 0;
        if (i < ui.station_count)
            eva_station_play(i);
        else {
            ui.page_no += (ui.more && i == ui.station_count) ? 1 : -1;
            if (ui.source) {
                eva_saved_list(ui.source);
                if (ui.page != NOTICE)
                    eva_goto(STATIONS, 0);
            } else
                request(LOOKUP);
        }
        break;
    case FM:
        eva_station_pause();
        break;
    case REMOVE_FAV:
        if (eva_favorite(false))
            eva_goto(FM, 0);
        break;
    case SETTINGS:
        setting_ok();
        break;
    case NETWORK:
        if (i == 3)
            back();
        else
            request(i == 0 ? SCAN : i == 1 ? AP : CHECK);
        break;
    case SSIDS:
        if (i == ui.ssid_count) {
            request(SCAN);
            break;
        }
        strcpy(ui.ssid, ui.aps[i].name);
        memset(ui.password, 0, sizeof(ui.password));
        ui.keyboard = 0;
        if (ui.aps[i].open)
            request(JOIN);
        else
            eva_goto(PASSWORD, 0);
        break;
    case DIAGNOSTICS:
        if (!eva_job_active())
            request(CHECK);
        break;
    case HELP:
        if (i < 2)
            ui.focus++;
        else
            back();
        break;
    case NOTICE:
        if (ui.select_other) {
            back();
            if (ui.track_count)
                ui.focus = (ui.track_index + 1) % ui.track_count;
        } else if (!eva_connected() && ui.after_error == PLATFORM) {
            eva_goto(PLATFORM, ui.qq);
            enter_settings();
            push_page(NETWORK, 0);
        } else if (ui.after_error == PASSWORD && ui.retry == JOIN)
            back();
        else if (ui.retry != NONE)
            request(ui.retry);
        else if (ui.after_error == RADIO_MENU) {
            ui.word[0] = 0;
            eva_goto(LETTERS, 0);
        } else
            back();
        break;
    case HOTSPOT:
    case WAITING:
        break;
    default:
        back();
    }
}
void eva_key(bsp_btn_t k, bsp_btn_ev_t e) {
    ui.activity = ui.now;
    if (ui.sleep) {
        ui.sleep = false;
        ui.suppress = true;
        eva_brightness(ui.settings.brightness);
        eva_invalidate();
    }
    if (ui.suppress) {
        if (e == BSP_BTN_CLICK || e == BSP_BTN_DOUBLE)
            ui.suppress = false;
        if (e == BSP_BTN_RELEASE && ui.hold_at == UINT32_MAX) {
            ui.suppress = false;
            ui.hold_at = 0;
        }
        if (e == BSP_BTN_LONG)
            ui.hold_at = UINT32_MAX;
        return;
    }
    if (e == BSP_BTN_PRESS || e == BSP_BTN_RELEASE)
        return;
    if (k == BSP_BTN_OK) {
        if (e == BSP_BTN_LONG) {
            if (ui.page == SETTINGS)
                leave_settings();
            else if (ui.page == HOTSPOT)
                back();
            else if (ui.page == WAITING || ui.page == LOGIN) {
                back();
                if (ui.page != WAITING)
                    enter_settings();
            } else if (ui.page == NOTICE) {
                back();
                if (ui.page != SETTINGS)
                    enter_settings();
            } else if (ui.page == DIAGNOSTICS)
                back();
            else if (ui.page >= DEVICE && ui.page <= PASSWORD)
                back();
            else
                enter_settings();
        } else if (e == BSP_BTN_DOUBLE)
            back();
        else if (e == BSP_BTN_CLICK)
            ok();
        return;
    }
    int d = k == BSP_BTN_UP ? -1 : 1;
    if (e == BSP_BTN_DOUBLE && k == BSP_BTN_UP && ui.page == FM) {
        if (eva_saved())
            eva_goto(REMOVE_FAV, 0);
        else
            eva_favorite(true);
        return;
    }
    if (e == BSP_BTN_LONG || e == BSP_BTN_HOLD) {
        if (ui.page == HOME || ui.page == LETTERS || ui.page == PASSWORD || ui.page >= SETTINGS ||
            ui.editing)
            return;
        if (e == BSP_BTN_HOLD && ui.now - ui.hold_at < 200)
            return;
        ui.hold_at = ui.now;
        ui.volume -= 5 * d;
        if (ui.volume > 100)
            ui.volume = 100;
        if (ui.volume < 0)
            ui.volume = 0;
        eva_change_volume();
        ui.popup = true;
        ui.volume_at = ui.now;
        return;
    }
    if (e != BSP_BTN_CLICK)
        return;
    if (ui.editing) {
        const eva_setting_item_t map[] = {EVA_SETTING_BRIGHTNESS, EVA_SETTING_SCREEN_OFF,
                                          EVA_SETTING_SCREENSAVER, EVA_SETTING_SCREENSAVER_BRIGHTNESS};
        eva_settings_adjust(&ui.settings, map[ui.edit - 4], -d);
        eva_brightness(ui.settings.brightness);
    } else if (ui.page == DIAGNOSTICS) {
        ui.diag_page = (ui.diag_page + 3 + d) % 3;
    } else if (ui.page == HOME) {
        ui.home = (ui.home + d + 3) % 3;
        ui.slide = d;
        ui.changed = ui.now;
    } else if (ui.page == PLAYER)
        request(d > 0 ? NEXT : PREVIOUS);
    else if (ui.page == FM && ui.on_air_count)
        eva_station_play(ui.on_air_index + d);
    else {
        int n = list_size();
        if (n) {
            ui.focus = (ui.focus + n + d) % n;
            ui.changed = ui.now;
        }
    }
}
void eva_tick(unsigned now) {
    ui.now = now;
    eva_services_tick();
    if (ui.hint[0] && now - ui.hint_at >= 2500)
        ui.hint[0] = 0;
    if (ui.popup && now - ui.volume_at >= 1500) {
        ui.popup = false;
        if (ui.editing) {
            eva_settings_t edit = ui.settings;
            ui.settings = ui.backup;
            save();
            ui.settings = edit;
        } else
            save();
    }
    if (ui.slide && now - ui.changed >= 200)
        ui.slide = 0;
    if (!ui.sleep && eva_settings_screen_due(&ui.settings, ui.activity, now)) {
        ui.sleep = true;
        eva_brightness(ui.settings.screensaver_enabled ? ui.settings.screensaver_brightness : 0);
    }
}
// 区间以 10 行为单位，两端都包含。仅对被选中的块执行绘制和 CRC。
static uint32_t rows(int first, int last) { return (UINT32_MAX << first) & (UINT32_MAX >> (31 - last)); }
uint32_t eva_dirty(bool input) {
    static unsigned previous, scroll_at, info_at, elapsed, duration;
    static bool sleep, moving, paused, buffering, saved, scanned, online, busy, clock_ready;
    static int battery, volume, diag, checks[4], business[2][4], lyric_y;
    static const uint8_t *cover;
    static char hint[sizeof(ui.hint)], detail[sizeof(ui.detail)], lyrics[sizeof(ui.lyrics)];
    uint32_t mask = 0;
    if (sleep != ui.sleep)
        mask = UINT32_MAX;
    sleep = ui.sleep;
    if (sleep)
        return mask;
    if (previous != revision)
        mask |= rows(5, 31);
    previous = revision;
    if (battery != ui.battery)
        mask |= rows(1, 5) | (ui.page == DEVICE ? rows(10, 13) : 0);
    battery = ui.battery;
    if (ui.slide || moving)
        mask |= rows(10, 25);
    moving = ui.slide != 0;
    int level = ui.popup ? ui.volume + 1 : 0;
    if (volume != level)
        mask |= rows(11, 19) | rows(26, 29);
    volume = level;
    if (strcmp(hint, ui.hint)) {
        strcpy(hint, ui.hint);
        mask |= rows(26, 29);
    }
    if (input && ui.page != HOME && ui.page != PLAYER && ui.page != FM)
        mask |= rows(5, 31);
    if (ui.now - scroll_at >= 80) {
        scroll_at = ui.now;
        mask |= eva_scroll_tiles();
    }
    if (ui.page == PLAYER) {
        if (cover != ui.cover)
            mask |= rows(11, 18);
        cover = ui.cover;
        if (elapsed != ui.elapsed || duration != ui.duration)
            mask |= rows(16, 19);
        elapsed = ui.elapsed;
        duration = ui.duration;
        if (lyric_y != lyric_shift() || memcmp(lyrics, ui.lyrics, sizeof(lyrics))) {
            lyric_y = lyric_shift();
            memcpy(lyrics, ui.lyrics, sizeof(lyrics));
            mask |= rows(19, 25);
        }
        if (buffering != ui.buffering || paused != ui.paused)
            mask |= rows(6, 9) | rows(25, 30);
        buffering = ui.buffering;
    } else if (ui.page == FM) {
        if (saved != ui.remembered)
            mask |= rows(19, 20);
        saved = ui.remembered;
        if (paused != ui.paused || strcmp(detail, ui.detail)) {
            strcpy(detail, ui.detail);
            mask |= rows(21, 30);
        }
    } else if (ui.page == LOGIN) {
        if (scanned != ui.qr_scanned)
            mask |= rows(5, 25);
        scanned = ui.qr_scanned;
    } else if (ui.page == DEVICE && ui.now - info_at >= 1000) {
        info_at = ui.now;
        mask |= rows(13, 24);
    } else if (ui.page == DIAGNOSTICS) {
        if (diag != ui.diag_page || busy != eva_job_active() || clock_ready != ui.clock_ready ||
            memcmp(checks, ui.checks, sizeof(checks)) || memcmp(business, ui.business, sizeof(business))) {
            diag = ui.diag_page;
            busy = eva_job_active();
            clock_ready = ui.clock_ready;
            memcpy(checks, ui.checks, sizeof(checks));
            memcpy(business, ui.business, sizeof(business));
            mask |= rows(5, 27);
        }
    }
    if ((ui.page == NETWORK || ui.page == DIAGNOSTICS || ui.page == NOTICE) && online != eva_connected()) {
        online = eva_connected();
        mask |= rows(5, 31);
    }
    paused = ui.paused;
    return mask;
}
#include "eva_views.inc"
