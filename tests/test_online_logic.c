#include "eva_directory.h"
#include "music_lyrics.h"
#include "music_playback_order.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
static bool rng(void *p, uint32_t *out) {
    unsigned *v = p;
    *out = *v = *v * 1664525U + 1013904223U;
    return true;
}
int main(void) {
    assert(eva_city_find("SZ", NULL, 0) == 5);
    assert(eva_city_find("CQ", NULL, 0) == 1);
    assert(eva_city_find("XA", NULL, 0) >= 1);
    eva_station_t items[6] = {0};
    char list[] = "#EXTM3U\r\n#RADIOBROWSERUUID:12345678-1234-1234-1234-123456789abc\r\n#EXTINF:1,"
                  "南通新闻\nhttps://example.org/a.mp3\n#EXTINF:1,无效\nhttps://example.org/a.m3u8\n";
    assert(eva_m3u(list, "南通", items) == 1);
    assert(!strcmp(items[0].name, "南通新闻"));
    assert(!eva_http_ok(503) && !eva_http_ok(404) && eva_http_ok(204));
    char m3u[1500] = {0};
    for (int i = 0; i < 7; i++) {
        size_t n = strlen(m3u);
        snprintf(
            m3u + n, sizeof(m3u) - n,
            "#RADIOBROWSERUUID:00000000-0000-0000-0000-%012d\n#EXTINF:1,X\nhttps://example.org/%d.%s\n", i,
            i / 2, i == 5 ? "m3u8" : "mp3");
    }
    bool more = false;
    assert(eva_m3u_page(m3u, "城市", items, &more) == 3 && more);
    char lines[3][100];
    music_lyrics_window("[00:01]一\n[00:02][00:04]二\n[00:03]三", 2500, lines);
    assert(!strcmp(lines[0], "一") && !strcmp(lines[1], "二") && !strcmp(lines[2], "三"));
    music_lyrics_window("[00:01]一\n[00:02][00:04]二\n[00:03]三", 3500, lines);
    assert(!strcmp(lines[2], "二"));
    unsigned seed = 77;
    music_playback_order_t q;
    assert(!music_playback_order_init(&q, &(music_playback_config_t){.rng = rng, .rng_ctx = &seed}));
    assert(!music_playback_order_bind(&q, MUSIC_PLAYBACK_SHUFFLE, "list", 3000, 42, 20000));
    unsigned prev = 42;
    for (int j = 0; j < 3; j++) {
        bool seen[3000] = {0};
        if (!j)
            seen[42] = true;
        for (int i = !j; i < 3000; i++) {
            music_playback_selection_t a, b;
            assert(!music_playback_order_peek(&q, 1, &a));
            uint32_t neighbors[8];
            assert(music_playback_order_neighbors(&q, neighbors, 8) == 8);
            assert(neighbors[0] == q.current);
            for (int k = 1; k < 8; ++k) assert(neighbors[k] < q.total && neighbors[k] != a.index);
            assert(!music_playback_order_peek(&q, 1, &b) && a.index == b.index && a.token == b.token);
            assert(a.index < 3000 && !seen[a.index] && prev != a.index);
            seen[a.index] = true;
            assert(!music_playback_order_commit(&q, &a));
            assert(!music_playback_order_peek(&q, -1, &b) && b.index == prev);
            music_playback_order_cancel(&q);
            prev = a.index;
        }
    }
    music_playback_order_clear(&q);
    // 目录比详情少一首，预留的额外位置不能进入播放序列，也不能遗失最后一首。
    assert(!music_playback_order_bind(&q, MUSIC_PLAYBACK_SHUFFLE, "", 308, 0, 32768));
    assert(music_playback_order_start_prepared(&q, "actual", 301, 300));
    assert(q.total == 301 && q.current == 300 && q.allocated_bytes == 308 * 6);
    for (unsigned round = 0; round < 3; ++round) {
        bool seen[301] = {0};
        if (!round) seen[300] = true;
        for (unsigned i = !round; i < 301; ++i) {
            music_playback_selection_t sel;
            assert(!music_playback_order_peek(&q, MUSIC_PLAYBACK_NEXT, &sel));
            assert(sel.index < 301 && !seen[sel.index]);
            seen[sel.index] = true;
            assert(!music_playback_order_commit(&q, &sel));
        }
    }
    assert(!music_playback_order_bind(&q, MUSIC_PLAYBACK_SHUFFLE, "same", 301, 99, 32768));
    assert(q.allocated_bytes == 308 * 6 && q.current == 99);
    music_playback_order_clear(&q);
    assert(music_playback_order_bind(&q, MUSIC_PLAYBACK_SHUFFLE, "too long", 5462, 0, 32768) ==
           MUSIC_PLAYBACK_BUDGET);
    assert(!music_playback_order_bind(&q, MUSIC_PLAYBACK_SHUFFLE, "limit", 5461, 0, 32768));
    uint16_t *initial = q.storage;
    for (int i = 1; i <= 10; i++) {
        assert(!music_playback_order_bind(&q, MUSIC_PLAYBACK_SHUFFLE, "limit", 5461, i, 32768));
        assert(q.storage == initial && q.allocated_bytes == 32766 && q.current == (unsigned)i);
    }
    music_playback_order_clear(&q);
    puts("OK: city, M3U, diagnostics, lyrics, three 3000-song rounds, retries and history");
}
