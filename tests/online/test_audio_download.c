#include "audio_download_stubs.h"
#include "audio_download.h"
#include "audio_stream_policy.h"
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum scenario { NORMAL, TIMEOUT, DISCONNECT, EARLY_EOF, IGNORE_RANGE, BAD_RANGE,
                TRUNCATED, CHUNKED, CANCEL_FULL, CHANGED_ETAG, SLOW_OPEN };
static atomic_uint clock_offset;
static enum scenario s_scenario;
#include "stream_tasks.h"
static atomic_uint s_opens, s_clients;
static atomic_bool hold_read, in_read;
static unsigned s_timeouts;
static bool s_broken;
static const size_t s_length = 40000;
struct test_http {
    esp_http_client_config_t config;
    size_t position, start;
    bool range;
};
void test_log(const char *tag, const char *format, ...) { (void)tag; (void)format; }
void esp_crt_bundle_attach(void) {}
static atomic_uint free_heap = 100000, largest = 50000;
// Only script the decoder's heap samples. The download task also queries heap for logging.
static _Thread_local unsigned after_free, after_largest, free_checks, largest_checks;
static _Thread_local int64_t decoder_time;
size_t heap_caps_get_free_size(unsigned caps)
{
    (void)caps;
    return after_free && ++free_checks > 1 ? after_free : free_heap;
}
size_t heap_caps_get_largest_free_block(unsigned caps)
{
    (void)caps;
    return after_largest && ++largest_checks > 1 ? after_largest : largest;
}
int64_t esp_timer_get_time(void)
{
    if (decoder_time) return decoder_time;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ((int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000) * 10 + clock_offset;
}
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *config)
{
    struct test_http *http = calloc(1, sizeof(*http)); assert(http);
    http->config = *config; atomic_fetch_add(&s_clients, 1); return http;
}
esp_err_t esp_http_client_set_header(esp_http_client_handle_t http, const char *key, const char *value)
{
    if (!strcmp(key, "Range")) {
        assert(!strncmp(value, "bytes=", 6));
        http->position = http->start = (size_t)strtoull(value + 6, NULL, 10); http->range = true;
    }
    if (!strcmp(key, "If-Range")) assert(!strcmp(value, "\"stable\""));
    return ESP_OK;
}
esp_err_t esp_http_client_open(esp_http_client_handle_t http, int length)
{
    if (s_scenario == SLOW_OPEN) clock_offset += 4000000;
    (void)http; (void)length; atomic_fetch_add(&s_opens, 1); return ESP_OK;
}
static void header(esp_http_client_handle_t http, char *key, char *value)
{
    esp_http_client_event_t event = {.event_id = HTTP_EVENT_ON_HEADER,
        .user_data = http->config.user_data, .header_key = key, .header_value = value};
    assert(http->config.event_handler(&event) == ESP_OK);
}
int64_t esp_http_client_fetch_headers(esp_http_client_handle_t http)
{
    header(http, "ETag", s_scenario == CHANGED_ETAG && http->range ? "\"changed\"" : "\"stable\"");
    if (http->range && s_scenario != IGNORE_RANGE) {
        char range[96];
        snprintf(range, sizeof(range), "bytes %zu-%zu/%zu", http->start + (s_scenario == BAD_RANGE), s_length - 1, s_length);
        header(http, "Content-Range", range);
    }
    return s_scenario == CHUNKED ? 0 : (int64_t)(s_length - http->start);
}
int esp_http_client_get_status_code(esp_http_client_handle_t http) { return http->range && s_scenario != IGNORE_RANGE ? 206 : 200; }
bool esp_http_client_is_chunked_response(esp_http_client_handle_t http) { (void)http; return s_scenario == CHUNKED; }
esp_err_t esp_http_client_set_redirection(esp_http_client_handle_t http) { (void)http; return ESP_FAIL; }
esp_err_t esp_http_client_get_url(esp_http_client_handle_t http, char *out, int length)
{
    (void)http; (void)out; (void)length; return ESP_FAIL;
}
esp_err_t esp_http_client_set_timeout_ms(esp_http_client_handle_t http, int ms) { (void)http; (void)ms; return ESP_OK; }
int esp_http_client_read(esp_http_client_handle_t http, char *out, int length)
{
    if (atomic_load(&hold_read)) {
        atomic_store(&in_read,true);
        while (atomic_load(&hold_read)) sleep_us(500);
    }
    bool fault = s_scenario == DISCONNECT || s_scenario == EARLY_EOF || s_scenario == IGNORE_RANGE ||
                 s_scenario == BAD_RANGE || s_scenario == TRUNCATED || s_scenario == CHANGED_ETAG;
    if (http->position >= 12288 && fault && (!s_broken || s_scenario == TRUNCATED)) {
        s_broken = true; return s_scenario == EARLY_EOF ? 0 : -1;
    }
    if ((s_scenario == TIMEOUT || s_scenario == SLOW_OPEN) && s_timeouts < 2) {
        ++s_timeouts;
        clock_offset += 1000000;
        return -ESP_ERR_HTTP_EAGAIN;
    }
    size_t n = (size_t)length < s_length - http->position ? (size_t)length : s_length - http->position;
    for (size_t i = 0; i < n; ++i) out[i] = (char)((http->position + i) % 251);
    http->position += n;
    return (int)n;
}
bool esp_http_client_is_complete_data_received(esp_http_client_handle_t http) { return http->position == s_length; }
esp_err_t esp_http_client_close(esp_http_client_handle_t http) { (void)http; return ESP_OK; }
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t http)
{
    atomic_fetch_sub(&s_clients, 1); free(http); return ESP_OK;
}
static void wait_tasks(void)
{
    for (unsigned i = 0; i < 1000 && atomic_load(&s_tasks); ++i) sleep_us(1000);
    assert(atomic_load(&s_tasks) == 0); assert(atomic_load(&s_clients) == 0);
}
static void run(enum scenario scenario, bool success)
{
    s_scenario = scenario; s_broken = false; s_timeouts = 0; atomic_store(&s_opens, 0);
    audio_download_t *download = NULL;
    assert(audio_download_start("https://test.invalid/audio", &download) == ESP_OK);
    size_t received = 0;
    int64_t deadline = esp_timer_get_time() + 120000000;
    while (!audio_download_finished(download) || audio_download_available(download)) {
        assert(esp_timer_get_time() < deadline);
        assert(audio_download_available(download) <= AUDIO_STREAM_NETWORK_BYTES);
        unsigned char data[333];
        size_t n = audio_download_read(download, data, sizeof(data));
        for (size_t i = 0; i < n; ++i) assert(data[i] == (received + i) % 251);
        received += n;
        if (!n) sleep_us(100);
    }
    assert((audio_download_result(download) == ESP_OK) == success);
    if (success) assert(received == s_length); else assert(received == 12288);
    if (scenario == DISCONNECT || scenario == EARLY_EOF) assert(atomic_load(&s_opens) == 2);
    if (scenario == TRUNCATED) assert(atomic_load(&s_opens) == 7);
    if (scenario == SLOW_OPEN) assert(atomic_load(&s_opens) == 1);
    audio_download_stop(download); wait_tasks();
}
static void wait_full(audio_download_t *d, size_t extra)
{
    int64_t deadline = esp_timer_get_time() + 10000000;
    while (audio_download_available(d) < AUDIO_STREAM_NETWORK_BYTES + extra) {
        assert(esp_timer_get_time() < deadline);
        sleep_us(100);
    }
}

static void fragmented_heap(void)
{
    s_scenario = NORMAL;
    audio_download_t *d = NULL;
    assert(audio_download_start("https://test.invalid/audio", &d) == ESP_OK);
    wait_full(d, 0);
    free_heap = 52428;
    largest = 19456;
    decoder_time = esp_timer_get_time();
    after_largest = 14848;
    // The only region large enough for a new TLS record must not be split.
    assert(!audio_download_prefetch(d, true));
    assert(audio_download_available(d) == AUDIO_STREAM_NETWORK_BYTES);
    decoder_time += 249999;
    assert(!audio_download_prefetch(d, true));
    assert(largest_checks == 2);
    decoder_time++;
    largest = 14848;
    largest_checks = 0;
    after_largest = 10240;
    assert(!audio_download_prefetch(d, true));
    assert(largest_checks == 2);
    decoder_time += 250000;
    after_largest = 0;
    after_free = 44 * 1024 - 1;
    assert(!audio_download_prefetch(d, true));
    assert(free_checks == 2);
    assert(audio_download_available(d) == AUDIO_STREAM_NETWORK_BYTES);
    decoder_time += 250000;
    after_free = 48320;
    free_checks = 0;
    // QQ playback sample. A smaller free region can fit one block without shrinking the largest.
    assert(!audio_download_prefetch(d, false));
    assert(audio_download_prefetch(d, true) == 4096);
    decoder_time = 0;
    wait_full(d, 4096);
    after_free = 0;
    assert(audio_download_prefetch(d, true) == 4096);
    size_t pos = 0;
    while (!audio_download_finished(d) || audio_download_available(d)) {
        uint8_t data[731];
        size_t n = audio_download_read(d, data, sizeof(data));
        for (size_t i = 0; i < n; i++) assert(data[i] == (pos + i) % 251);
        pos += n;
        if (!n) sleep_us(100);
    }
    assert(pos == s_length && audio_download_result(d) == ESP_OK);
    audio_download_stop(d);
    wait_tasks();
    free_heap = 100000;
    largest = 50000;
}

static void elastic(bool stop_full)
{
    s_scenario = DISCONNECT;
    s_broken = false;
    audio_download_t *d = NULL;
    assert(audio_download_start("https://test.invalid/audio", &d) == ESP_OK);
    wait_full(d, 0);
    free_heap = 48 * 1024 - 1;
    assert(!audio_download_prefetch(d, true));
    free_heap = 100000;
    largest = 8192;
    assert(!audio_download_prefetch(d, true));
    largest = 50000;
    for (unsigned i = 1; i <= 5; i++) {
        assert(audio_download_prefetch(d, true) == i * 4096);
        wait_full(d, i * 4096);
    }
    assert(audio_download_prefetch(d, true) == 20480);
    if (!stop_full) {
        size_t pos = 0;
        while (!audio_download_finished(d) || audio_download_available(d)) {
            uint8_t data[733];
            size_t n = audio_download_read(d, data, sizeof(data));
            for (size_t i = 0; i < n; ++i)
                assert(data[i] == (pos + i) % 251);
            pos += n;
            if (pos < 20480) assert(audio_download_prefetch(d, false) == 20480 - pos);
            else if (pos < 30000) audio_download_prefetch(d, true);
            if (!n) sleep_us(100);
        }
        assert(pos == s_length && audio_download_result(d) == ESP_OK);
    }
    audio_download_stop(d);
    wait_tasks();
}

int main(void)
{
    fragmented_heap();
    elastic(false);
    elastic(true);
    run(SLOW_OPEN, true);
    run(NORMAL, true); run(TIMEOUT, true); run(DISCONNECT, true); run(EARLY_EOF, true);
    run(IGNORE_RANGE, false); run(BAD_RANGE, false); run(TRUNCATED, false);
    run(CHUNKED, true); run(CHANGED_ETAG, false);
    s_scenario = CANCEL_FULL;
    audio_download_t *download = NULL;
    assert(audio_download_start("https://test.invalid/audio", &download) == ESP_OK);
    int64_t deadline = esp_timer_get_time() + 10000000;
    while (audio_download_available(download) < AUDIO_STREAM_NETWORK_BYTES) {
        assert(esp_timer_get_time() < deadline); sleep_us(100);
    }
    audio_download_stop(download); wait_tasks();
    char long_url[1025];memset(long_url,'x',sizeof(long_url));memcpy(long_url,"https://test.invalid/",21);long_url[1024]=0;
    assert(audio_download_start(long_url,&download)==ESP_ERR_INVALID_ARG);
    long_url[1023]=0;
    assert(audio_download_start(long_url,&download)==ESP_OK);
    audio_download_stop(download);wait_tasks();
    atomic_store(&hold_read,true);
    assert(audio_download_start("https://test.invalid/delayed",&download)==ESP_OK);
    while (!atomic_load(&in_read)) sleep_us(100);
    audio_download_stop(download);
    assert(atomic_load(&s_tasks)==1 && atomic_load(&s_clients)==1);
    atomic_store(&hold_read,false);
    wait_tasks();
    puts("Audio downloader: PASS (elastic buffering, slow handshake, recovery and cancellation)");
    return 0;
}
