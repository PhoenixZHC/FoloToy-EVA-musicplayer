#include "eva_radio_stream.h"
#include "eva_radio_model.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/time.h>
typedef struct test_stream *StreamBufferHandle_t;
#ifdef EVA_ONLINE
#include "radio_limits.inc"
#define pdPASS 1
#include "online/stream_tasks.h"
#else
typedef bool atomic_bool;
typedef int atomic_int;
typedef unsigned char atomic_uchar;
typedef unsigned atomic_uint;
#define atomic_load(p) (*(p))
#define atomic_store(p, value) (*(p) = (value))

#define INPUT_SIZE (24U * 1024U)
#endif
#define PCM_SIZE 4608U
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NO_MEM 1
#define ESP_ERR_TIMEOUT 2
#define ESP_ERR_HTTP_EAGAIN 3
#define ESP_ERR_HTTP_CONNECTING 4
#define HTTP_EVENT_ON_CONNECTED 1
#define HTTP_EVENT_ON_HEADER 2
#define ESP_AUDIO_ERR_OK 0
#define ESP_AUDIO_ERR_DATA_LACK 1
#define ESP_AUDIO_ERR_MEM_LACK 2
#define MALLOC_CAP_INTERNAL 0
#define MALLOC_CAP_8BIT 0
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
#define pdMS_TO_TICKS(ms) (ms)
typedef int esp_err_t;
typedef int esp_audio_err_t;
typedef unsigned TickType_t;
typedef struct { const char *url; unsigned id; } eva_radio_station_t;
typedef struct { uint8_t *buffer; size_t len, consumed; } esp_audio_dec_in_raw_t;
typedef struct { uint8_t *buffer; size_t len, decoded_size; } esp_audio_dec_out_frame_t;
typedef struct { unsigned bits_per_sample, channel, sample_rate; } esp_audio_dec_info_t;
typedef struct { int event_id; const char *header_key, *header_value; } esp_http_client_event_t;
typedef int (*event_callback_t)(esp_http_client_event_t *);
typedef struct {
    const char *url; int timeout_ms, buffer_size; event_callback_t event_handler;
    bool is_async;
    void *crt_bundle_attach; int max_redirection_count;
} esp_http_client_config_t;
typedef void *esp_http_client_handle_t;

static atomic_bool s_cancel;
static atomic_int s_status;
static atomic_uchar s_volume = 70;
static atomic_uint s_allocation_failures, s_last_failed_size;
static bool s_type_seen, s_type_ok, s_headers_valid;
static eva_radio_icy_t s_icy;
static const char *TAG;
static void *esp_crt_bundle_attach;
static bool s_open_connected;
#ifdef EVA_ONLINE
static _Atomic int64_t now_us;
static atomic_uint writes;
#else
static int64_t now_us;
static unsigned writes;
#endif
static int64_t queued_until_us, underrun_us;
static unsigned read_position, max_writes;
static int timeout_ms;
static int esp_http_client_get_socket(void *http) { (void)http; return 42; }
#define SOL_SOCKET 1
#define SO_RCVTIMEO 2
static int setsockopt(int fd, int level, int option, const void *value, size_t length)
{
    const struct timeval *wait = value;
    assert(fd == 42 && level == SOL_SOCKET && option == SO_RCVTIMEO);
    assert(length == sizeof(*wait));
#ifdef EVA_ONLINE
    assert(wait->tv_sec == 1);
#else
    assert(wait->tv_sec * 1000 + wait->tv_usec / 1000 == timeout_ms);
#endif
    return 0;
}
static bool inject_jitter, initial_timeout, short_timeout_seen, fail_read, end_stream;
static bool bad_audio, bad_decode, long_jitter, resumed_after_stall;
static unsigned restart_position, refill_bytes;
#ifdef EVA_ONLINE
static unsigned stall_after, stall_polls;
static bool reduced_stream, recover_stall;
static atomic_bool s_busy;
enum retry_scenario { NO_RETRIES, ALL_FAILED, READY_PLAYS, READY_STALLS, READY_CANCELLED };
static enum retry_scenario scenario;
static unsigned clients_created, clients_closed;
#endif

static int64_t esp_timer_get_time(void) { return now_us; }
static TickType_t xTaskGetTickCount(void) { return (TickType_t)(now_us / 1000); }
static unsigned esp_get_free_heap_size(void) { return 20000; }
static unsigned heap_caps_get_largest_free_block(unsigned caps) { (void)caps; return 9000; }
static unsigned uxTaskGetStackHighWaterMark(void *task) { (void)task; return 3000; }
static const char *esp_err_to_name(int err) { (void)err; return "mock"; }
static void report_tcp_receive(void *http) { (void)http; }
#define report_stream_diagnostics(...) ((void)0)
static int esp_mp3_dec_open(void *config, int size, void **decoder)
{ (void)config; (void)size; *decoder = (void *)1; return ESP_AUDIO_ERR_OK; }
static void esp_mp3_dec_close(void *decoder) { (void)decoder; }
static int esp_mp3_dec_decode(void *decoder, esp_audio_dec_in_raw_t *raw,
                              esp_audio_dec_out_frame_t *frame, esp_audio_dec_info_t *info)
{
    (void)decoder;
    if (bad_decode && writes) return 99;
    assert(raw->len == 208);
    raw->consumed = raw->len;
    frame->decoded_size = 1152 * 2;
    *info = (esp_audio_dec_info_t){ .bits_per_sample = 16, .channel = 1, .sample_rate = 44100 };
    now_us += 3000;
    return ESP_AUDIO_ERR_OK;
}
static event_callback_t callback;
static bool async_open, cancel_connect, partial_request, cancel_headers, block_failed;
static bool cancel_handoff;
static unsigned pending, header_waits, opens, headers, blocking, cleanups, redirects;
static int64_t open_delay, pending_delay;
static const char *mime = "audio/mpeg", *icy_interval, *second_interval, *second_mime;
static bool redirect_with_metadata;
static void *esp_http_client_init(const esp_http_client_config_t *config)
{
#ifdef EVA_ONLINE
    if (scenario != NO_RETRIES) {
        assert(++clients_created <= 5);
        assert((strstr(config->url, "/64k.mp3") != NULL) == (clients_created % 3 == 1));
        read_position = stall_polls = 0;
        stall_after = clients_created == 4 || scenario == READY_STALLS ? 15400 : 0;
    }
#endif
    timeout_ms = config->timeout_ms;
    callback = config->event_handler;
    async_open = config->is_async;
    opens = headers = blocking = cleanups = 0;
    return (void *)1;
}
static int bounded_http_make_blocking(void *h)
{
    assert(h && async_open);
    blocking++;
    return block_failed ? ESP_FAIL : ESP_OK;
}
static int esp_http_client_set_header(void *h, const char *key, const char *value)
{ (void)h; (void)key; (void)value; return ESP_OK; }
static int esp_http_client_open(void *h, int bytes)
{
    assert(h && !bytes);
    opens++;
#ifdef EVA_ONLINE
    if (scenario != NO_RETRIES && (clients_created <= 3 || scenario == ALL_FAILED))
        return ESP_FAIL;
#endif
    now_us += open_delay;
    if (cancel_handoff && async_open) {
        atomic_store(&s_cancel, true);
        return ESP_ERR_HTTP_EAGAIN;
    }
    if (cancel_connect) atomic_store(&s_cancel, true);
    if (pending) {
        now_us += pending_delay;
        pending--;
        return pending ? ESP_ERR_HTTP_CONNECTING : ESP_ERR_HTTP_EAGAIN;
    }
    callback(&(esp_http_client_event_t){.event_id = HTTP_EVENT_ON_CONNECTED});
    return partial_request ? ESP_ERR_HTTP_EAGAIN : ESP_OK;
}
static int esp_http_client_fetch_headers(void *h)
{
    assert(h);
    headers++;
    if (cancel_headers) atomic_store(&s_cancel, true);
    if (header_waits) {
        header_waits--;
        now_us += timeout_ms * 1000LL;
        return -ESP_ERR_HTTP_EAGAIN;
    }
    // IDF 5.5.4 dispatches header events without propagating a callback error.
    if (redirects && redirect_with_metadata) {
        callback(&(esp_http_client_event_t){HTTP_EVENT_ON_HEADER, "Content-Type", "audio/mpeg"});
        callback(&(esp_http_client_event_t){HTTP_EVENT_ON_HEADER, "icy-metaint", "8192"});
    } else {
        if (mime) callback(&(esp_http_client_event_t){HTTP_EVENT_ON_HEADER, "Content-Type", mime});
        if (second_mime) callback(&(esp_http_client_event_t){HTTP_EVENT_ON_HEADER, "Content-Type", second_mime});
        if (icy_interval) callback(&(esp_http_client_event_t){HTTP_EVENT_ON_HEADER, "ICY-MetaInt", icy_interval});
        if (second_interval) callback(&(esp_http_client_event_t){HTTP_EVENT_ON_HEADER, "icy-metaint", second_interval});
    }
    return 0;
}
static int esp_http_client_get_status_code(void *h) { (void)h; return redirects ? 302 : 200; }
static int esp_http_client_set_redirection(void *h)
{
    (void)h;
    assert(redirects);
    redirects--;
    pending = 1;
    return ESP_OK;
}
static int esp_http_client_set_timeout_ms(void *h, int value)
{
    (void)h; timeout_ms = value;
    if (value < 10) short_timeout_seen = true;
    return ESP_OK;
}
static void esp_http_client_close(void *h) { (void)h; }
static void esp_http_client_cleanup(void *h)
{
    assert(h);
    cleanups++;
#ifdef EVA_ONLINE
    if (scenario != NO_RETRIES) assert(++clients_closed == clients_created);
#endif
}
static int esp_http_client_get_errno(void *h) { (void)h; return 0; }
static int esp_http_client_read(void *h, char *out, int want)
{
    (void)h;
    assert(want > 0 && want <= (int)INPUT_SIZE);
#ifdef EVA_ONLINE
    if (stall_after && read_position >= stall_after) {
        assert(timeout_ms == 1000);
        now_us += 1000000;
        assert(++stall_polls <= 10);
        if (recover_stall && stall_polls == 3) stall_after = 0;
        return -ESP_ERR_HTTP_EAGAIN;
    }
    if (stall_after && (unsigned)want > stall_after - read_position)
        want = (int)(stall_after - read_position);
    if (fail_read && read_position >= RADIO_RESERVE_BYTES) return -1;
#else
    if (fail_read && writes) return -1;
#endif
    if (end_stream && read_position >= 4160) return 0;
    if (initial_timeout) { initial_timeout = false; now_us += 1500000; return -ESP_ERR_HTTP_EAGAIN; }
#ifdef EVA_ONLINE
    if (inject_jitter && read_position == RADIO_RESERVE_BYTES) {
        sleep_us(10000);
        inject_jitter = false;
        return -ESP_ERR_HTTP_EAGAIN;
    }
#else
    /* 设备已预存音频时，模拟 200 ms 无网络数据；长读取会耗尽 I2S 队列。 */
    int64_t jitter_end_us = long_jitter ? 4500000 : 800000;
    if (inject_jitter && now_us >= 600000 && now_us < jitter_end_us) {
        int64_t wait = jitter_end_us - now_us;
        if (wait > timeout_ms * 1000LL) {
            now_us += timeout_ms * 1000LL;
            return -ESP_ERR_HTTP_EAGAIN;
        }
        now_us += wait;
        restart_position = read_position;
        resumed_after_stall = true;
    }
#endif
    static const uint8_t header[] = {0xff, 0xfb, 0x50, 0xc0};
    if (end_stream && (unsigned)want > 4160 - read_position) want = (int)(4160 - read_position);
    for (int i = 0; i < want; i++, read_position++)
        out[i] = read_position % 208 < 4 ? header[read_position % 208] : 0;
    return want;
}
static int bsp_audio_init_playback(void) { return ESP_OK; }
static int bsp_audio_set_format(unsigned hz, unsigned bits, unsigned ch)
{ assert(hz == 44100 && bits == 16 && ch == 1); return ESP_OK; }
static void bsp_audio_set_volume(int volume) { assert(volume == 70); }
static void bsp_audio_deinit(void) {}
static int bsp_audio_write(const void *pcm, size_t bytes)
{
    (void)pcm;
    assert(bytes == 2304);
#ifdef EVA_ONLINE
    sleep_us(300);
#else
    if (resumed_after_stall) {
        refill_bytes = read_position - restart_position;
        resumed_after_stall = false;
    }
#endif
    if (bad_audio) return ESP_FAIL;
    if (writes && queued_until_us < now_us) underrun_us += now_us - queued_until_us;
    if (queued_until_us < now_us) queued_until_us = now_us;
    queued_until_us += 26122;
    if (queued_until_us - now_us > 32000) now_us = queued_until_us - 32000;
    if (++writes >= max_writes) atomic_store(&s_cancel, true);
    return ESP_OK;
}

#include "radio_player_under_test.inc"
static radio_handoff_t *handoff;

static int run(bool jitter, bool first_timeout)
{
    now_us = queued_until_us = underrun_us = 0;
    writes = read_position = 0; max_writes = 160;
    refill_bytes = restart_position = 0; resumed_after_stall = false;
    inject_jitter = jitter; initial_timeout = first_timeout; short_timeout_seen = false;
    atomic_store(&s_cancel, false); atomic_store(&s_status, EVA_RADIO_STOPPED);
    eva_radio_station_t station = { .url = "http://test/stream", .id = 3 };
    bool played;
#ifdef EVA_ONLINE
    int result = play_stream(&station, &played, reduced_stream, handoff);
#else
    int result = play_stream(&station, &played, false, handoff);
#endif
    printf("jitter=%d first_timeout=%d writes=%u underrun_us=%lld short_read=%d result=%d\n",
           jitter, first_timeout, writes, (long long)underrun_us, short_timeout_seen, result);
#ifdef EVA_ONLINE
    for (int i = 0; i < 1000 && atomic_load(&s_tasks); i++) sleep_us(100);
    assert(!atomic_load(&s_tasks));
    assert(played == (writes >= 115));
#else
    if (writes) assert(played);
#endif
    return result;
}

#ifdef EVA_ONLINE
static void check_retry_limit(enum retry_scenario test)
{
    scenario = test;
    clients_created = clients_closed = 0;
    now_us = queued_until_us = underrun_us = 0;
    writes = 0;
    max_writes = test == READY_CANCELLED ? 5 : 74 + 160;
    s_cancel = false;
    s_busy = true;
    strcpy(stream_url, "https://lhttp.qtfm.cn/live/1234/64k.mp3");
    assert(xTaskCreate(online_task, "online_fm", 6144, NULL, 4, NULL) == pdPASS);
    for (unsigned i = 0; i < 4000 && atomic_load(&s_tasks); ++i) sleep_us(500);
    assert(!s_busy && !atomic_load(&s_tasks));
    printf("scenario=%d created=%u closed=%u writes=%u status=%d\n",
           test, clients_created, clients_closed, writes, s_status);
    assert(clients_created == (test == ALL_FAILED ? 4 : 5) && clients_closed == clients_created);
    if (test == ALL_FAILED) {
        assert(!writes && s_status == EVA_RADIO_FAILED);
    } else if (test == READY_STALLS) {
        assert(writes == 2 * (15400 / 208) && s_status == EVA_RADIO_FAILED);
    } else {
        assert(writes == max_writes && s_status == EVA_RADIO_STOPPED);
    }
    stall_after = 0;
    scenario = NO_RETRIES;
}

static void check_stalled_reserve(unsigned bytes, bool prepared, bool reduced,
                                  bool alternate, unsigned expected_polls)
{
    radio_handoff_t route = {
        .next_url = alternate ? "https://test.invalid/backup" : NULL,
        .ready = prepared ? (void *)1 : NULL,
    };
    handoff = &route;
    reduced_stream = reduced;
    stall_after = bytes;
    stall_polls = 0;
    assert(run(false, false) != ESP_OK);
    printf("stalled bytes=%u polls=%u handoff=%d writes=%u\n",
           bytes, stall_polls, route.attempted, writes);
    assert(stall_polls == expected_polls);
    assert(route.attempted == (expected_polls == 4));
    assert((route.ready != NULL) == route.attempted);
    assert(writes == bytes / 208);
    if (route.ready) esp_http_client_cleanup(route.ready);
    stall_after = 0;
    reduced_stream = false;
    handoff = NULL;
}

static void check_radio_headers(void)
{
    const char *url = "https://test.invalid/radio";
    esp_http_client_handle_t http;
    mime = "audio/mpegurl";
    assert(open_stream(url, 6000, &http, NULL) != ESP_OK && !http && cleanups == 1);
    mime = "audio/mp3x; charset=UTF-8";
    assert(open_stream(url, 6000, &http, NULL) != ESP_OK && !http && cleanups == 1);
    mime = "text/html";
    second_mime = "audio/mp3";
    assert(open_stream(url, 6000, &http, NULL) != ESP_OK && !http && cleanups == 1);
    second_mime = NULL;
    mime = "  AuDiO/Mp3 \t; charset=UTF-8";
    icy_interval = "\t8192  ";
    assert(open_stream(url, 6000, &http, NULL) == ESP_OK && http && s_icy.interval == 8192);
    esp_http_client_cleanup(http);
    mime = "audio/mpeg; bitrate=64";
    second_interval = "4096";
    assert(open_stream(url, 6000, &http, NULL) != ESP_OK && !http && cleanups == 1);
    second_interval = NULL;
    icy_interval = "1048576";
    assert(open_stream(url, 6000, &http, NULL) == ESP_OK && http && s_icy.interval == 1048576);
    esp_http_client_cleanup(http);
    const char *invalid[] = {"", "0", "+128", "32.0", "9 99", "1048577", "999999999999999999999"};
    for (unsigned i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
        icy_interval = invalid[i];
        assert(open_stream(url, 6000, &http, NULL) != ESP_OK && !http && cleanups == 1);
    }
    icy_interval = NULL;
    redirect_with_metadata = true;
    redirects = 1;
    mime = NULL;
    assert(open_stream(url, 6000, &http, NULL) != ESP_OK && !http && cleanups == 1);
    redirects = 1;
    mime = "audio/mpeg";
    assert(open_stream(url, 6000, &http, NULL) == ESP_OK && http && !s_icy.interval);
    esp_http_client_cleanup(http);
    redirect_with_metadata = false;
}

static void check_stream_open(void)
{
    const char *url = "https://test.invalid/radio";
    esp_http_client_handle_t http;
    pending = 2;
    header_waits = redirects = 1;
    assert(open_stream(url, 3500, &http, NULL) == ESP_OK);
    assert(async_open && http && opens == 5 && headers == 3 && blocking == 2 && !cleanups);
    esp_http_client_cleanup(http);

    cancel_connect = true;
    pending = 1;
    assert(open_stream(url, 3500, &http, NULL) != ESP_OK);
    assert(!http && opens == 1 && !headers && !blocking && cleanups == 1);
    cancel_connect = false;
    atomic_store(&s_cancel, false);

    partial_request = true;
    assert(open_stream(url, 3500, &http, NULL) != ESP_OK);
    assert(!http && opens == 1 && !headers && cleanups == 1);
    partial_request = false;

    pending = 1;
    open_delay = 3500000;
    assert(open_stream(url, 3500, &http, NULL) == ESP_ERR_TIMEOUT);
    assert(!http && opens == 1 && !headers && cleanups == 1);
    open_delay = 0;

    // A buffered handoff can finish the same pending handshake while the old audio drains.
    StreamBufferHandle_t queue = xStreamBufferCreate(8192, 1);
    uint8_t old_audio[4096] = {0};
    assert(xStreamBufferSend(queue, old_audio, sizeof(old_audio), 0) == sizeof(old_audio));
    pending = 1;
    pending_delay = 3505000;
    open_delay = 100000;
    assert(open_stream(url, 3500, &http, queue) == ESP_OK);
    assert(opens == 2 && headers == 1 && !cleanups && xStreamBufferBytesAvailable(queue) == 4096);
    esp_http_client_cleanup(http);
    pending = 1;
    pending_delay = 4900000;
    assert(open_stream(url, 3500, &http, queue) == ESP_ERR_TIMEOUT);
    assert(opens == 1 && !headers && cleanups == 1);
    assert(xStreamBufferReceive(queue, old_audio, sizeof(old_audio), 0) == sizeof(old_audio));
    pending = 1;
    pending_delay = 3505000;
    assert(open_stream(url, 3500, &http, queue) == ESP_ERR_TIMEOUT);
    assert(opens == 1 && !headers && cleanups == 1);
    vStreamBufferDelete(queue);
    pending_delay = open_delay = 0;

    // A request sent just after the connect budget still fits within the shared deadline.
    open_delay = 3516000;
    assert(open_stream(url, 3500, &http, NULL) == ESP_OK && opens == 1 && headers == 1);
    esp_http_client_cleanup(http);
    open_delay = 5500000;
    assert(open_stream(url, 3500, &http, NULL) == ESP_ERR_TIMEOUT && !headers && cleanups == 1);
    open_delay = 0;

    // 跳转后的建连不能重新获得整轮预算。
    redirects = 1;
    open_delay = 3000000;
    assert(open_stream(url, 3500, &http, NULL) == ESP_ERR_TIMEOUT);
    assert(!http && opens == 2 && headers == 1 && cleanups == 1 && !pending);
    open_delay = 0;

    cancel_headers = true;
    header_waits = 1;
    assert(open_stream(url, 3500, &http, NULL) != ESP_OK);
    assert(!http && opens == 1 && headers == 1 && blocking == 1 && cleanups == 1);
    cancel_headers = false;
    atomic_store(&s_cancel, false);

    block_failed = true;
    assert(open_stream(url, 3500, &http, NULL) != ESP_OK);
    assert(!http && !headers && blocking == 1 && cleanups == 1);
    block_failed = false;

    header_waits = 20;
    assert(open_stream("http://test.invalid/radio", 3500, &http, NULL) == ESP_ERR_TIMEOUT);
    assert(!async_open && !http && !blocking && opens == 1 && headers == 6 && cleanups == 1);
    header_waits = 0;
}
#endif

int main(void)
{
    setbuf(stdout, NULL);
#ifdef EVA_ONLINE
    check_radio_headers();
    check_stream_open();
    check_retry_limit(ALL_FAILED);
    check_retry_limit(READY_PLAYS);
    check_retry_limit(READY_STALLS);
    check_retry_limit(READY_CANCELLED);
#endif
    assert(run(false, false) == ESP_OK);
    assert(writes == 160);
    assert(run(true, false) == ESP_OK);
    assert(underrun_us < 10000);
#ifdef EVA_ONLINE
    assert(!short_timeout_seen && !inject_jitter);
#else
    assert(short_timeout_seen);
    long_jitter = true; assert(run(true, false) == ESP_OK);
    printf("refill_after_long_stall=%u\n", refill_bytes);
    assert(refill_bytes >= INPUT_SIZE - 512 - 208); long_jitter = false;
#endif
    assert(run(false, true) == ESP_OK);
    fail_read = true; assert(run(false, false) != ESP_OK); fail_read = false;
#ifdef EVA_ONLINE
    // 原线路恰好装满预存就断开，尾部完整帧仍须输出，下一次接管预连的句柄。
    radio_handoff_t prepared = { .next_url = "https://test.invalid/backup" };
    handoff = &prepared;
    fail_read = true;
    assert(run(false, false) != ESP_OK);
    assert(writes == RADIO_RESERVE_BYTES / 208 && prepared.attempted && prepared.ready);
    fail_read = false;
    prepared.next_url = NULL;
    assert(run(false, false) == ESP_OK && writes == 160 && !prepared.ready);
    // 模拟旧连接 EOF 后用户退出，预连任务必须释放新连接并让播放任务返回。
    prepared = (radio_handoff_t){ .next_url = "https://test.invalid/backup" };
    fail_read = cancel_handoff = true;
    run(false, false);
    assert(prepared.attempted && !prepared.ready && atomic_load(&s_cancel));
    assert(opens == 1 && !headers && cleanups == 1);
    fail_read = cancel_handoff = false;
    handoff = NULL;
    // 同台线路卡在预存门槛以下，仍应在已收音频可播放时开始交接。
    check_stalled_reserve(15400, true, true, true, 4);
    check_stalled_reserve(28 * 1024, false, true, true, 4);
    check_stalled_reserve(19 * 1024, false, false, true, 4);
    check_stalled_reserve(4096, true, true, true, 10);
    check_stalled_reserve(15400, false, false, false, 10);
    // 第三次超时后恢复的原流应继续播放，不应另开连接。
    prepared = (radio_handoff_t){ .next_url = "https://test.invalid/backup" };
    handoff = &prepared;
    stall_polls = 0;
    stall_after = 15400;
    recover_stall = true;
    assert(run(false, false) == ESP_OK);
    assert(stall_polls == 3 && writes == 160 && !prepared.attempted && !prepared.ready);
    recover_stall = false;
    handoff = NULL;
#endif
    bad_audio = true; assert(run(false, false) != ESP_OK); bad_audio = false;
    bad_decode = true; assert(run(false, false) != ESP_OK); bad_decode = false;
    end_stream = true; assert(run(false, false) != ESP_OK); assert(writes == 20); end_stream = false;
    puts("radio player buffering tests passed");
    return 0;
}
