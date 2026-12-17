#define O EVA_ORANGE
#define M EVA_PINK
#define G EVA_GREEN
#define box(x, y, w, h) eva_box(x, y, w, h, 0, O)
#define center(y, s) eva_text(4, y, 232, 16, 1, O, s)
static void header(const char *mode, const char *title, const char *sub) {
    box(142, 63, 94, 30);
    eva_text(142, 78, 94, 16, 1, O, mode);
    eva_scroll(9, sub ? 68 : 73, 131, 20, O, title, ui.now - ui.changed);
    if (sub)
        eva_scroll(9, 89, 131, 16, O, sub, ui.now - ui.changed);
}
static const char *platform(void) { return ui.qq ? "QQ 音乐" : "网易云音乐"; }
static void menu_label(int i, char line[160]) {
    const char *s = NULL;
    switch (ui.page) {
    case PLATFORM:
        s = ((const char *[]){"网易云音乐", "QQ 音乐", "网易云账号管理", "QQ 音乐账号管理", "返回主页"})[i];
        break;
    case LIBRARY:
        if (i < ui.list_count)
            snprintf(line, 160, "%s   %d 首", ui.lists[i], ui.list_sizes[i]);
        else if (i < library_settings())
            s = next_lists() && i == ui.list_count ? "下一页" : "上一页";
        else
            s = i == library_settings() ? "播放模式" : "音乐账号";
        break;
    case SONGS:
        if (i < ui.track_count)
            snprintf(line, 160, "%s%02u  %s",
                     ui.playing && ui.list_index == ui.active_list && ui.active_track == ui.offset + i
                         ? "▶ "
                         : "",
                     ui.offset + i + 1, ui.tracks[i]);
        else
            s = ui.more_tracks && i == ui.track_count ? "下一页" : "上一页";
        break;
    case ORDER:
        snprintf(line, 160, "%s    %s", i ? "随机播放" : "顺序播放", i == ui.shuffle ? "当前" : "");
        break;
    case ACCOUNT:
        s = ((const char *[]){"切换平台", "退出登录", "重新扫码", "返回"})[i];
        break;
    case RADIO_MENU:
        s = ((const char *[]){"搜索城市", "我的收藏", "最近收听", "返回播放"})[i];
        break;
    case CITIES:
        snprintf(line, 160, "%s    %s", ui.cities[i]->name, ui.cities[i]->province);
        break;
    case STATIONS:
        if (i < ui.station_count)
            s = ui.stations[i].name;
        else
            s = ui.more && i == ui.station_count ? "下一页" : "上一页";
        break;
    case SETTINGS: {
        int j = setting(i);
        const eva_settings_t *v = &ui.settings;
        const char *label = items[j];
        switch (j) {
        case 2:
            snprintf(line, 160, "%s    %s", label, ui.shuffle ? "随机" : "顺序");
            break;
        case 3:
            snprintf(line, 160, "%s    %s", label, platform());
            break;
        case 4:
        case 7:
            snprintf(line, 160, "%s    %u%%", label, j == 4 ? v->brightness : v->screensaver_brightness);
            break;
        case 5:
            if (v->screen_off_seconds)
                snprintf(line, 160, "%s    %u 秒", label, v->screen_off_seconds);
            else
                s = "自动熄屏    常亮";
            break;
        case 6:
            s = v->screensaver_enabled ? "屏保开关    开启" : "屏保开关    关闭";
            break;
        case 8:
            s = "网络设置    Wi-Fi 配网";
            break;
        case 10:
            snprintf(line, 160, "版本    %s", eva_version());
            break;
        default:
            s = label;
        }
        break;
    }
    case NETWORK:
        s = ((const char *[]){"设备配网", "热点配网", "网络检测", "返回设置"})[i];
        break;
    case SSIDS:
        if (i == ui.ssid_count)
            s = "重新扫描";
        else
            snprintf(line, 160, "%s  %s", ui.aps[i].name, ui.aps[i].open ? "开放" : "");
        break;
    default:
        break;
    }
    if (s)
        snprintf(line, 160, "%s", s);
}
static void menu(void) {
    char line[160] = {0};
    int n = list_size(), first = ui.focus - 2;
    if (first > n - 5)
        first = n - 5;
    if (first < 0)
        first = 0;
    bool list = ui.page == CITIES || ui.page == STATIONS || ui.page == LIBRARY || ui.page == SONGS ||
                ui.page == SSIDS;
    switch (ui.page) {
    case PLATFORM:
        header("在线音乐", "", NULL);
        eva_bitmap(9, 57, EV_PLATFORM);
        break;
    case LIBRARY:
        snprintf(line, sizeof(line), "第 %u 页", ui.list_offset / EVA_LIST_PAGE_SIZE + 1);
        header("我的歌单", platform(),
               ui.partial_library ? "收藏歌单加载失败"
               : !ui.qq && (ui.limited || ui.list_offset) ? line
               : ui.limited       ? "仅前 20 个"
                                  : "已登录");
        break;
    case SONGS:
        header("选择歌曲", ui.lists[ui.list_index], ui.shuffle ? "随机播放" : "顺序播放");
        break;
    case ORDER:
        header("听歌设置", "播放模式", NULL);
        break;
    case ACCOUNT:
        header("音乐账号", ui.account_qq ? "QQ 音乐" : "网易云音乐", "账号管理");
        break;
    case RADIO_MENU:
        header("网络电台", "", NULL);
        eva_bitmap(9, 57, EV_FM);
        break;
    case CITIES:
        header("搜索城市", "选择城市", ui.word);
        break;
    case STATIONS:
        snprintf(line, sizeof(line), "第 %d 页", ui.page_no + 1);
        header("网络电台",
               ui.source == 1   ? "我的收藏"
               : ui.source == 2 ? "最近收听"
               : ui.auto_tune   ? ui.station.city
                                : ui.cities[ui.city_index]->name,
               line);
        break;
    case SETTINGS:
        header("系统设置", "参数调整", NULL);
        break;
    case NETWORK:
        header("系统设置", "网络设置", eva_connected() ? "Wi-Fi 已连接" : "Wi-Fi 未连接");
        break;
    case SSIDS:
        header("设备配网", "选择网络", "2.4 GHz");
        break;
    default:
        return;
    }
    for (int row = 0; row < 5; row++) {
        int i = first + row, x = list ? 4 : 8, y = list ? 120 + 32 * row : 103 + 36 * row, w = 240 - 2 * x;
        if (i >= n && !list)
            break;
        if (y >= eva_tile() + 10 || y + 30 <= eva_tile())
            continue;
        eva_box(x, y, w, 30, i == ui.focus ? G : 0, O);
        if (i >= n)
            continue;
        line[0] = 0;
        menu_label(i, line);
        eva_scroll(x + 6, y + 15, w - 12, 16, O, line, i == ui.focus ? ui.now - ui.changed : 0);
    }
    if (list) {
        eva_box(4, 286, 232, 28, G, O);
        snprintf(line, sizeof(line), "第 %d 项 / 共 %d 项", ui.focus + 1, n);
        center(300, line);
    } else
        center(297, ui.editing            ? "上下调整 / OK 确认"
                    : ui.page == SETTINGS ? "上下选择 / OK 编辑或查看"
                                          : "上下选择 / OK 确认");
}
static void key_view(void) {
    bool city = ui.page == LETTERS;
    header(city ? "搜索城市" : "设备配网", city ? "首字母" : "输入密码", city ? "城市拼音" : ui.ssid);
    box(8, 104, 224, 38);
    char word[80];
    if (city) {
        snprintf(word, sizeof(word), "%s_", ui.word);
        eva_text(10, 123, 220, 20, 1, O, word);
    } else {
        int n = strlen(ui.password);
        snprintf(word, sizeof(word), "%.*s_   %d / 63", n > 12 ? 12 : n, "************", n);
        center(123, word);
    }
    const char *set = charset[city ? 1 : ui.keyboard];
    for (int i = 0; set[i]; i++) {
        int x = 9 + i % 9 * 25, y = 150 + i / 9 * 26;
        eva_box(x, y, 22, 23, ui.focus == i ? M : 0, O);
        eva_text(x, y + 12, 22, 16, 1, O, (char[]){set[i], 0});
    }
    for (int i = 0; i < (city ? 3 : 4); i++) {
        int w = city ? 76 : 57, x = 8 + i * w;
        const char *s = city ? ((const char *[]){"删除", "完成", "返回"})[i]
                             : ((const char *[]){ui.keyboard ? "abc" : "ABC",
                                                 ui.keyboard == 2 ? "符号" : "123", "删除", "连接"})[i];
        eva_box(x, 232, w - 4, 28, i + 26 == ui.focus ? G : 0, O);
        eva_text(x, 246, w - 4, 16, 1, O, s);
    }
    center(289, city ? "上下选字母 / OK 输入" : "上下选键 / OK 确认");
    eva_fill(3, 313, 234, 2, G);
}
static void player(void) {
    header(ui.paused ? "已暂停" : ui.buffering ? "缓冲中" : ui.shuffle ? "随机播放" : "顺序播放", "", NULL);
    if (ui.qq)
        eva_bitmap(9, 57, EV_QQ);
    else
        eva_bitmap(9, 57, EV_NET);
    box(8, 106, 224, 82);
    int x = ui.cover ? 81 : 15;
    if (ui.cover) {
        eva_pixels(15, 114, 60, 60, ui.cover);
        if (ui.artist_photo) {
            eva_fill(15, 161, 60, 13, 0);
            eva_text(15, 167, 60, 12, 1, O, "ARTIST");
        }
    }
    eva_scroll(x, 124, 228 - x, 20, O, ui.song, ui.now - ui.changed);
    eva_scroll(x, 147, 228 - x, 14, O, ui.artist, ui.now - ui.changed);
    eva_time(x, ui.elapsed);
    char s[32];
    snprintf(s, sizeof(s), "/ %02u:%02u", ui.duration / 60, ui.duration % 60);
    eva_text(x + 70, 172, 77, 14, 0, O, s);
    eva_fill(8, 191, 224, 4, G);
    if (ui.duration)
        eva_fill(8, 191, ui.elapsed >= ui.duration ? 224 : 224 * ui.elapsed / ui.duration, 4, O);
    box(4, 198, 232, 57);
    int shift = lyric_shift();
    if (shift)
        eva_lyric_text(190 + shift, 12, O, ui.leaving_lyric);
    for (int i = 0; i < 3; i++)
        eva_lyric_text(208 + i * 18 + shift, i == 1 ? 14 : 12, i == 1 ? M : O, ui.lyrics[i]);
    eva_fill(9, 220, 3, 13, M);
    eva_fill(228, 220, 3, 13, M);
    eva_controls(NULL, 4, ui.paused ? 3 : 1);
}
static void fm_view(void) {
    char seq[40];
    snprintf(seq, sizeof(seq), "电台 %02d/%02d", ui.on_air_index + 1, ui.on_air_count);
    header("网络电台", ui.station.city, seq);
    box(8, 106, 224, 82);
    if (eva_width(ui.station.name, 20) > 210)
        eva_scroll(15, 147, 210, 20, O, ui.station.name, ui.now - ui.changed);
    else
        eva_text(12, 147, 216, 20, 1, O, ui.station.name);
    center(198, ui.remembered ? "★ 已收藏 / 双击 OK 菜单" : "☆ 未收藏 / 双击 OK 菜单");
    box(4, 210, 232, 42);
    eva_fill(13, 227, 8, 8, ui.paused ? O : M);
    center(231, ui.paused ? "已暂停" : ui.detail);
    eva_controls((const char *[]){"上台", "播放", "下台", "暂停"}, 4, ui.paused ? 3 : 1);
}
static void info(void) {
    bool diag = ui.page == DIAGNOSTICS;
    if (diag && ui.diag_page) {
        int qq = ui.diag_page - 1;
        header("业务记录", qq ? "QQ 音乐" : "网易云音乐", "最近一次请求");
        const char *labels[] = {"登录", "读取歌单", "读取歌曲", "播放启动", "时间同步"};
        for (int i = 0; i < 5; i++) {
            int y = 103 + i * 36;
            int state = i < 4 ? ui.business[qq][i] : (ui.clock_ready ? 1 : -1);
            box(8, y, 224, 30);
            eva_text(14, y + 15, 105, 16, 0, O, labels[i]);
            eva_text(119, y + 15, 106, 16, 2, state < 0 ? M : O,
                     state == 0  ? "未请求"
                     : state > 0 ? "成功"
                     : i == 4    ? "等待同步"
                                 : "失败");
        }
        center(297, "上下翻页 / 双击返回");
        return;
    }
    header(diag ? "网络检测" : "系统设置", diag ? (eva_job_active() ? "正在检测" : "检测完成") : "设备状态",
           NULL);
    for (int i = 0; i < 5; i++) {
        int y = 103 + i * 36;
        box(8, y, 224, 30);
        if (y >= eva_tile() + 10 || y + 30 <= eva_tile())
            continue;
        const char *name =
            diag ? ((const char *[]){"Wi-Fi", "互联网", "网易云音乐", "QQ 音乐", "电台目录"})[i]
                 : ((const char *[]){"剩余电量", "Wi-Fi", "信号", "本地时间", "版本"})[i];
        char s[32] = "--";
        int color = O;
        if ((diag && i == 0) || (!diag && i == 1))
            strcpy(s, eva_connected() ? "已连接" : "未连接");
        else if (diag) {
            int status = ui.checks[i - 1];
            if (status == 0)
                strcpy(s, "待检测");
            else if (status < 0) {
                strcpy(s, "连接失败");
                color = M;
            } else if (eva_http_ok(status))
                strcpy(s, "入口可达");
            else {
                snprintf(s, sizeof(s), "HTTP %d", status);
                color = M;
            }
        } else if (i == 0 && ui.battery >= 0)
            snprintf(s, sizeof(s), "%d%%", ui.battery);
        else if (i == 2 && eva_connected())
            snprintf(s, sizeof(s), "%d dBm", eva_rssi());
        else if (i == 3)
            eva_clock_text(s, sizeof(s));
        else if (i == 4)
            snprintf(s, sizeof(s), "%s", eva_version());
        eva_text(14, y + 15, 105, 16, 0, O, name);
        eva_text(119, y + 15, 106, 16, 2, color, s);
    }
    center(297, diag ? "上下翻页 / OK 重测" : "双击 OK 返回设置");
}
static void login(void) {
    header("扫码登录", platform(), ui.qr_scanned ? "已扫码" : "等待扫码");
    box(8, 106, 224, 148);
    if (ui.qr_scanned)
        center(176, "请在手机上确认登录");
    else if (ui.qr_bits && ui.qr_size) {
        int n = ui.qr_size, scale = 144 / (n + 8);
        int side = scale ? (n + 8) * scale : 144;
        int x = (240 - side) / 2, y = 180 - side / 2;
        eva_fill(x, y, side, side, 65535);
        int margin = scale ? 4 * scale : 4, inner = side - 2 * margin;
        for (int r = eva_tile(); r < eva_tile() + 10; r++) {
            if (r < y + margin || r >= y + side - margin)
                continue;
            int yy = (r - y - margin) * n / inner;
            for (int j = 0; j < inner; j++) {
                int xx = j * n / inner;
                if (!(ui.qr_bits[yy * ((n + 7) / 8) + xx / 8] & (128 >> (xx % 8))))
                    eva_fill(x + margin + j, r, 1, 1, 0);
            }
        }
    }
    center(274, ui.qq ? "使用 QQ 音乐 App 扫码" : "使用网易云音乐 App 扫码");
    center(298, "双击 OK 返回");
}
void eva_draw(void) {
    if (ui.sleep) {
        if (ui.settings.screensaver_enabled)
            eva_nerv();
        return;
    }
    eva_top(ui.battery);
    switch (ui.page) {
    case HOME:
        eva_paint_home(ui.home, ui.slide * (int)(200 - (ui.now - ui.changed)) * 240 / 200);
        break;
    case PLAYER:
        player();
        break;
    case FM:
        fm_view();
        break;
    case LOGIN:
        login();
        break;
    case LETTERS:
    case PASSWORD:
        key_view();
        break;
    case DEVICE:
    case DIAGNOSTICS:
        info();
        break;
    case HELP: {
        static const char *const lines[][9] = {
            {"主页操作", "上 / 下：向左 / 向右", "OK：进入当前功能", "长按 OK：系统设置", "", "列表操作",
             "上 / 下：移动光标", "OK：选择当前项", "双击 OK：返回上一级"},
            {"听歌和电台", "上下：切歌或换台", "OK：播放或暂停", "长按上下：调节音量", "长按 OK：系统设置",
             "", "听歌双击 OK：歌曲列表", "电台双击 OK：打开菜单", "电台双击上：收藏或取消"},
            {"搜索城市", "上下：选择拼音首字母", "OK：输入当前字母", "选择完成：查看城市",
             "双击 OK：返回上一级", "", "屏保或熄屏后", "首次按键只唤醒", "再次按键执行操作"}};
        header("系统设置", "参数调整", NULL);
        box(8, 103, 224, 190);
        for (int j = 0; j < 9; j++)
            eva_text(14, 117 + 20 * j, 213, 16, 0, O, lines[ui.focus][j]);
        center(306, "上下翻页 / 双击 OK 返回");
        break;
    }
    case HOTSPOT:
        header("网络热点", "网络设置", "热点配网");
        box(8, 106, 224, 82);
        center(120, "连接设备热点");
        eva_text(10, 145, 220, 20, 1, M, ui.ap_name);
        char pass[36];
        snprintf(pass, sizeof(pass), "热点密码  %s", ui.ap_password);
        center(172, pass);
        box(4, 206, 232, 46);
        center(229, "http://192.168.4.1/");
        center(271, "浏览器打开上方地址");
        center(299, "双击 OK 返回网络设置");
        break;
    case WAITING:
    case NOTICE:
    case VERSION:
    case LOGOUT:
    case REMOVE_FAV: {
        const char *title = ui.message, *desc = ui.detail, *action = ui.retry ? "OK 重试" : "OK 返回";
        if (ui.page == WAITING) {
            title = job_title(ui.retry);
            desc = "正在处理，请稍候";
            action = "请稍候";
        }
        if (ui.page == VERSION) {
            title = "EVA PLAYER";
            desc = eva_version();
            action = "OK 返回";
        }
        if (ui.page == LOGOUT) {
            title = "退出当前账号？";
            desc = ui.account_qq ? "QQ 音乐" : "网易云音乐";
            action = "OK 退出";
        }
        if (ui.page == REMOVE_FAV) {
            title = "取消收藏？";
            desc = ui.station.name;
            action = "OK 取消收藏";
        }
        if (ui.page == NOTICE && ui.after_error == RADIO_MENU)
            action = "OK 搜索";
        if (ui.page == NOTICE && ui.retry == CHECK)
            action = "OK 检测";
        if (ui.page == NOTICE && ui.select_other)
            action = "OK 换歌";
        if (ui.page == NOTICE && ui.retry == QR)
            action = "OK 扫码";
        if (ui.page == NOTICE && ui.after_error == PASSWORD && ui.retry == JOIN)
            action = "OK 修改";
        if (ui.page == NOTICE && ui.after_error == PLATFORM && !eva_connected())
            action = "OK 配网";
        header(ui.radio ? "网络电台" : "系统提示", ui.page == VERSION ? "版本信息" : "操作提示", NULL);
        box(8, 106, 224, 82);
        eva_text(10, 147, 220, 20, 1, O, title);
        box(4, 206, 232, 46);
        if (eva_width(desc, 16) > 218)
            eva_scroll(10, 229, 220, 16, O, desc, ui.now - ui.changed);
        else
            center(229, desc);
        eva_controls((const char *[]){"返回", action}, 2, 1);
        break;
    }
    default:
        menu();
    }
    if (ui.popup)
        eva_volume(ui.volume);
    else if (ui.hint[0]) {
        eva_box(4, 267, 232, 32, 0, M);
        eva_text(7, 283, 226, 16, 1, O, ui.hint);
    }
}
