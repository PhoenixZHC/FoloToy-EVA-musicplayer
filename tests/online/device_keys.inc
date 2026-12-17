/* Only for a locally attached test board. Never log passwords, QR data or user content. */
#include <unistd.h>
#include "eva_radio_player.h"

static void device_test_poll(void) {
    static unsigned sequence;
    static char request[8];
    static size_t size;
    char ch;
    for (int n = 0; n < 12 && read(STDIN_FILENO, &ch, 1) == 1; n++) {
        if (ch == '\r' || ch == '\n') {
            request[size] = 0;
            size = 0;
            if (strncmp(request, "EVA!", 4) || strlen(request) != 5)
                continue;
            const char *codes = "udobsvmf";
            const char *k = strchr(codes, request[4]);
            if (k) {
                const input_t actions[] = {{BSP_BTN_UP, BSP_BTN_CLICK}, {BSP_BTN_DOWN, BSP_BTN_CLICK},
                    {BSP_BTN_OK, BSP_BTN_CLICK}, {BSP_BTN_OK, BSP_BTN_DOUBLE}, {BSP_BTN_OK, BSP_BTN_LONG},
                    {BSP_BTN_UP, BSP_BTN_LONG}, {BSP_BTN_DOWN, BSP_BTN_LONG}, {BSP_BTN_UP, BSP_BTN_DOUBLE}};
                input_t a = actions[k-codes];
                key(a.key, a.event, NULL);
                sequence++;
            } else if (request[4] == '?') {
                ESP_LOGI("hil", "seq=%u page=%d focus=%d home=%d busy=%d net=%d sync=%d batt=%d "
                         "volume=%d bright=%d off=%d sleep=%d edit=%d popup=%d scan=%d cities=%d stations=%d "
                         "radio=%d paused=%d fav=%d lists=%d base=%u morelists=%d tracks=%d sec=%u shuffle=%d qr=%d "
                         "track=%u cover=%d artist=%d lyric=%d line_at=%u rssi=%d retry=%d check=%d,%d,%d,%d error=%d tiles=%u dma=%u lost=%u heap=%u",
                         sequence, ui.page, ui.focus, ui.home, eva_job_active(), eva_connected(),
                         ui.clock_ready, ui.battery, ui.volume, ui.settings.brightness,
                         ui.settings.screen_off_seconds, ui.sleep, ui.editing, ui.popup, ui.ssid_count,
                         ui.city_count, ui.station_count, eva_radio_player_status(), ui.paused,
                         ui.remembered, ui.list_count, ui.list_offset, ui.limited, ui.track_count, ui.elapsed, ui.shuffle, ui.qr_size,
                         ui.active_track, ui.cover != NULL, ui.cover && ui.artist_photo, ui.lyrics[0][0] || ui.lyrics[2][0],
                         ui.lyric_at, eva_connected() ? eva_rssi() : 0,
                         ui.retry, ui.checks[0], ui.checks[1], ui.checks[2], ui.checks[3], failed, blocks,
                         timeouts, atomic_load(&dropped), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
            }
            return;
        }
        if (size < sizeof(request)-1)
            request[size++] = ch;
        else
            size=0;
    }
}
