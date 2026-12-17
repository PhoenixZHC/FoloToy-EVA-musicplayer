#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=build_online/host
mkdir -p "$out"
if [[ -n "${ZIG:-}" ]]; then
    cc=("$ZIG" cc)
    # 历史 Python 回归会直接调用 gcc。在隔离的构建目录提供等价入口。
    if ! command -v gcc >/dev/null; then
        printf '#!/bin/bash\nexec %q cc "$@"\n' "$ZIG" > "$out/gcc"
        chmod +x "$out/gcc"
    fi
else
    cc=("${CC:-cc}")
fi
test_c() {
    local name=$1;shift
    "${cc[@]}" -std=gnu11 -Wall -Werror "$@" -o "$out/$name"
    timeout 25 "$out/$name"
    echo "$name passed"
}
printf '#pragma once\ntypedef int esp_err_t;\n' > "$out/esp_err.h"
printf '.section .rodata\n.global assets\nassets:\n.incbin "main/online_assets/online.bin"\n' > "$out/assets.S"
test_c display -Imain tests/test_online_display.c main/eva_paint.c "$out/assets.S"
sed -n '/^static bool failed, pending_dma;/,/^static void report(/{ /^static void report(/!p; }' main/main.c > "$out/dma.inc"
test_c dma -Imain -I"$out" -Icomponents/bsp/include tests/online/test_dma.c main/eva_paint.c "$out/assets.S"
sed -n '/^void eva_network_tick(/,$p' main/eva_network.c > "$out/network.inc"
test_c network -Imain -I"$out" -Icomponents/bsp/include tests/online/test_network_tick.c
test_c logic -Imain -Imain/music tests/test_online_logic.c main/eva_directory.c main/music/{music_playback_order,music_lyrics}.c
test_c radio_stream -Imain tests/test_eva_radio_stream.c main/eva_radio_stream.c
test_c ui -Imain -I"$out" -Icomponents/bsp/include tests/test_online_ui.c main/{eva_online,eva_directory,eva_paint,eva_settings}.c "$out/assets.S"
p=tests/online
a=components/audio_stream
q=components/qqmusic_direct_client
n=components/netease_direct_client
b=components/bounded_http
j="${IDF_PATH:?set IDF_PATH}/components/json/cJSON"
crypto="${MBED_ROOT:-$HOME/.local/share/netease-host/usr}"
# 使用固件原函数，隔离 IDF 网络登录和硬件驱动。
{
    sed -n '1,/^#else$/ { /^esp_err_t audio_stream_pause(/,/^}/p; /^esp_err_t audio_stream_resume(/,/^}/p; }' "$a/audio_stream.c"
    sed -n '/^audio_stream_state_t audio_stream_state(/,/^}/p; /^bool audio_stream_is_active(/,/^}/p' "$a/audio_stream.c"
    sed -n '/^static music_playback_order_t order;/,/^static bool guard(/{ /^static bool guard(/!p; }' main/eva_music.c
    sed -n '/^static void clear_song(/,/^void eva_release_music(/{ /^void eva_release_music(/!p; }' main/eva_music.c
    sed -n '/^static bool again(/,/^esp_err_t eva_music_run(/{ /^esp_err_t eva_music_run(/!p; }' main/eva_music.c
    sed -n '/^void eva_toggle_music(/,$p' main/eva_music.c
    sed -n '/^#define CAPACITY /,/^static esp_err_t fetch(/{ /^static esp_err_t fetch(/!p; }' main/eva_fm.c
    sed -n '/^static bool requested, recorded/,/^static char mirror/{ /^static char mirror/!p; }' main/eva_fm.c
    sed -n '/^esp_err_t eva_find_stations(/,$p' main/eva_fm.c
} > "$out/flow.inc"
test_c flow -DEVA_HOST_FLOW -DESP_PLATFORM -I$p/direct_stubs -I$p/artwork_stubs -I"$out" -Imain -Imain/music -Icomponents/bsp/include -Icomponents/netease_client/include -I$n/include -I$q/include -I$a/include "$p/test_eva_flow.c" main/eva_directory.c main/music/{music_playback_order,music_lyrics}.c
test_c lyrics -Imain/music "$p/test_music_lyrics.c" main/music/music_lyrics.c
test_c provider -DESP_PLATFORM -I$p/direct_stubs -Imain/music -Icomponents/netease_client/include -I$n/include -I$q/include "$p/test_music_provider.c" main/music/music_provider.c
test_c artwork_policy -Imain/music "$p/test_music_artwork_policy.c" main/music/music_artwork_policy.c
test_c artwork -DQQMUSIC_HOST_TEST -Imain/music -I$p/artwork_stubs -I$p/qqmusic_stubs -I$q/include -I$b/include "$p/test_music_artwork.c" main/music/music_artwork{,_policy}.c main/music/music_cover_png.c -lz
mkdir -p "$out/download/freertos"
for header in esp_err.h esp_crt_bundle.h esp_heap_caps.h esp_http_client.h esp_log.h esp_timer.h freertos/{FreeRTOS,stream_buffer,task}.h;do
    printf '#pragma once\n' > "$out/download/$header"
done
test_c download_flow -pthread -D_POSIX_C_SOURCE=200809L -include "$p/audio_download_stubs.h" -I"$out/download" -I$a "$p/test_audio_download.c" "$a/audio_download.c" "$a/audio_stream_policy.c"
test_c audio -I$a/include -I$a "$p/test_audio_stream.c" "$a/audio_stream.c" "$a/audio_stream_policy.c"
test_c bounded -I$p/bounded_http_stubs -I$b/include "$p/test_bounded_http.c" "$b/bounded_http.c"
for type in json mqtt qr_png parse;do
    src=("$q/qqmusic_$type.c")
    if [[ $type == parse ]];then src+=("$q/qqmusic_json.c");fi
    test_c "qq_$type" -I$q/include -DQQMUSIC_HOST_TEST "$p/test_qqmusic_$type.c" "${src[@]}"
done
test_c qq_session -DQQMUSIC_HOST_TEST -I$p/qqmusic_stubs -I$q/include -I$b/include -I"$j" "$p/test_qqmusic_session.c" "$q"/qqmusic_{json,parse,client}.c "$j/cJSON.c" -lm
for type in client http memory;do
    src=()
    if [[ $type != memory ]];then src+=("$n/netease_direct_client.c" "$n/direct_stream.c");fi
    test_c "netease_$type" -DNETEASE_DIRECT_HOST_TEST -I$p/direct_stubs -I$n/include -I$n -I"$j" -I"$crypto/include" "$p/test_netease_direct_$type.c" "${src[@]}" "$j/cJSON.c" "$crypto/lib/x86_64-linux-gnu/libmbedcrypto.a" -lm
done
