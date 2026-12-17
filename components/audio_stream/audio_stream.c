#include "audio_stream.h"
#include "audio_stream_policy.h"

#include <string.h>

#ifdef ESP_PLATFORM
#include "audio_download.h"
#include "bsp_audio.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mp3dec.h"

#include <stdlib.h>

#define AUDIO_STREAM_URL_LEN 1024
/* Keep enough compressed audio for a frame while leaving TLS headroom for
 * playlist/metadata requests made while playback remains active. */
/* Two Helix MAINBUF_SIZE windows fit; reserve RAM for artwork and 16 KiB TLS records. */
#define AUDIO_STREAM_INPUT_BYTES (4 * 1024)
#define AUDIO_STREAM_PCM_SAMPLES 2304
#define AUDIO_STREAM_TASK_STACK 5120
#define AUDIO_STREAM_DEFAULT_VOLUME 35
#define AUDIO_STREAM_MIN_VOLUME 0
#define AUDIO_STREAM_MAX_VOLUME 100
#define AUDIO_STREAM_OUTPUT_CHANNELS 1
#define AUDIO_STREAM_TASK_PRIORITY 6

static const char *TAG = "audio_stream";

#include <stdatomic.h>
static atomic_bool s_running;
static char s_url[AUDIO_STREAM_URL_LEN];
static atomic_bool s_stop_requested;
static atomic_bool s_pause_requested;
static atomic_bool s_prefetch;
static atomic_uint s_extra;
static _Atomic(audio_stream_state_t) s_state = AUDIO_STREAM_STOPPED;
static _Atomic(uint32_t) s_elapsed_ms;
static atomic_int s_volume_percent = AUDIO_STREAM_DEFAULT_VOLUME;


static int clamp_volume(int percent)
{
    if (percent < AUDIO_STREAM_MIN_VOLUME) return AUDIO_STREAM_MIN_VOLUME;
    if (percent > AUDIO_STREAM_MAX_VOLUME) return AUDIO_STREAM_MAX_VOLUME;
    return percent;
}

static int skip_id3v2_tag(const uint8_t *data, int bytes)
{
    if (bytes < 10 || memcmp(data, "ID3", 3) != 0) return 0;
    return 10 + ((data[6] & 0x7f) << 21) + ((data[7] & 0x7f) << 14) +
           ((data[8] & 0x7f) << 7) + (data[9] & 0x7f);
}

static void compact_buffer(uint8_t *buffer, int *bytes_left, uint8_t **read_ptr)
{
    if (*bytes_left > 0 && *read_ptr != buffer) {
        memmove(buffer, *read_ptr, (size_t)*bytes_left);
    }
    *read_ptr = buffer;
}

static bool wait_if_paused(void)
{
    while (!s_stop_requested && s_pause_requested) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    if (s_stop_requested) return false;
    return true;
}

static esp_err_t decode_and_play(audio_download_t *download,
                                 uint8_t *input,
                                 int16_t *pcm,
                                 HMP3Decoder decoder)
{
    uint8_t *read_ptr = input;
    int bytes_left = 0;
    int skipped_id3 = 0;
    int id3_remaining = 0;
    uint32_t current_rate = 0;
    uint32_t fraction = 0;
    int applied_volume = -1;
    int decode_errors = 0;
    bool eof = false;
    bool decoder_needs_data = false;
    bool prebuffer = true;
    int64_t refill_start = 0;
    unsigned underruns = 0;
    int64_t report_us = esp_timer_get_time();
    int64_t max_read_us = 0, max_decode_us = 0, max_write_us = 0;
    unsigned frames = 0, network_reads = 0, network_bytes = 0;

    for (;;) {
        if (!wait_if_paused()) return ESP_OK;
        size_t previous_extra = s_extra;
        s_extra = audio_download_prefetch(download, s_prefetch);

        if (prebuffer) {
            s_state = AUDIO_STREAM_BUFFERING;
            // 先把本地输入填满，基础队列能同时再存 8 KiB，不增加起播时的内存。
            if (bytes_left < AUDIO_STREAM_INPUT_BYTES) {
                compact_buffer(input, &bytes_left, &read_ptr);
                int n = audio_download_read(download, input + bytes_left, AUDIO_STREAM_INPUT_BYTES - bytes_left);
                bytes_left += n;
                if (n) decoder_needs_data = false;
            }
            size_t queued = audio_download_available(download);
            bool finished = audio_download_finished(download);
            if (!audio_stream_buffer_ready(queued, finished) ||
                (!finished && s_prefetch && underruns &&
                 audio_stream_wait_for_extra(queued, s_extra, s_extra > previous_extra,
                                             esp_timer_get_time() - refill_start))) {
                vTaskDelay(pdMS_TO_TICKS(10));
                continue;
            }
            if (underruns)
                ESP_LOGI(TAG, "refill ms=%u bytes=%u",
                         (unsigned)((esp_timer_get_time() - refill_start) / 1000),
                         (unsigned)queued + bytes_left);
            prebuffer = false;
        }

        if (!eof && audio_stream_needs_refill(bytes_left, decoder_needs_data)) {
            compact_buffer(input, &bytes_left, &read_ptr);
            int space = AUDIO_STREAM_INPUT_BYTES - bytes_left;
            if (space <= 0) return ESP_ERR_INVALID_RESPONSE;
            int64_t start = esp_timer_get_time();
            int read = (int)audio_download_read(download, input + bytes_left, (size_t)space);
            /* Acquire completion before the final receive: the producer may
             * have queued its last chunk after the first empty receive. */
            bool finished = audio_download_finished(download);
            if (read == 0 && finished)
                read = (int)audio_download_read(download, input + bytes_left, (size_t)space);
            int64_t cost = esp_timer_get_time() - start;
            if (cost > max_read_us) max_read_us = cost;
            network_reads++;
            if (read > 0) network_bytes += (unsigned)read;
            if (read == 0 && finished) {
                esp_err_t result = audio_download_result(download);
                if (result != ESP_OK) return result;
                if (bytes_left == 0) return ESP_OK;
                eof = true;
            } else if (read == 0 && (bytes_left == 0 || decoder_needs_data)) {
                /* Do not alternate tiny fragments with silence: rebuild a
                 * useful reserve while the independent producer keeps reading. */
                prebuffer = true;
                refill_start = esp_timer_get_time();
                ++underruns;
                ESP_LOGW(TAG, "Rebuffer audio: underruns=%u local=%d", underruns, bytes_left);
                continue;
            }
            bytes_left += read;
            if (read > 0) decoder_needs_data = false;
        }

        if (id3_remaining > 0) {
            int discard = bytes_left < id3_remaining ? bytes_left : id3_remaining;
            read_ptr += discard;
            bytes_left -= discard;
            id3_remaining -= discard;
            if (id3_remaining > 0) continue;
            skipped_id3 = 1;
        }

        if (!skipped_id3 && bytes_left >= 10) {
            int id3_len = skip_id3v2_tag(read_ptr, bytes_left);
            if (id3_len > 0) {
                int discard = bytes_left < id3_len ? bytes_left : id3_len;
                read_ptr += discard;
                bytes_left -= discard;
                id3_remaining = id3_len - discard;
                if (id3_remaining > 0) continue;
            }
            skipped_id3 = 1;
        }

        int sync = MP3FindSyncWord(read_ptr, bytes_left);
        if (sync < 0) {
            if (eof) return ESP_OK;
            if (bytes_left > 1) {
                read_ptr += bytes_left - 1;
                bytes_left = 1;
            }
            decoder_needs_data = true;
            continue;
        }
        read_ptr += sync;
        bytes_left -= sync;

        if (!audio_stream_can_decode(bytes_left, eof)) {
            if (eof) return ESP_ERR_INVALID_RESPONSE;
            decoder_needs_data = true;
            continue;
        }
        uint8_t *frame_start = read_ptr;
        int frame_available = bytes_left;
        int64_t decode_start = esp_timer_get_time();
        int err = MP3Decode(decoder, &read_ptr, &bytes_left, pcm, 0);
        int64_t decode_us = esp_timer_get_time() - decode_start;
        if (decode_us > max_decode_us) max_decode_us = decode_us;
        if (err != 0) {
            if (err == ERR_MP3_INVALID_FRAMEHEADER || err == ERR_MP3_INVALID_SIDEINFO) {
                /* Helix can advance only the pointer on an invalid side-info
                 * block. Resync both values past this false sync word. */
                read_ptr = frame_start + 1;
                bytes_left = frame_available - 1;
            }
            decoder_needs_data = true;
            if (eof) return ESP_ERR_INVALID_RESPONSE;
            decode_errors++;
            if (decode_errors <= 3 || decode_errors % 50 == 0) {
                ESP_LOGW(TAG, "mp3 decode retry: err=%d buffered=%d", err, bytes_left);
            }
            if (bytes_left == AUDIO_STREAM_INPUT_BYTES || decode_errors >= 50) {
                ESP_LOGE(TAG, "mp3 decode failed: err=%d retries=%d", err, decode_errors);
                return ESP_FAIL;
            }
            continue;
        }
        decode_errors = 0;

        MP3FrameInfo frame = {0};
        MP3GetLastFrameInfo(decoder, &frame);
        if (frame.samprate <= 0 || frame.bitsPerSample != 16 || frame.outputSamps <= 0) {
            ESP_LOGE(TAG, "unsupported mp3 frame: rate=%d bits=%d output_samps=%d",
                     frame.samprate,
                     frame.bitsPerSample,
                     frame.outputSamps);
            return ESP_FAIL;
        }

        if ((uint32_t)frame.samprate != current_rate) {
            current_rate = (uint32_t)frame.samprate;
            fraction = 0;
            esp_err_t format_err = bsp_audio_set_format(current_rate, 16, AUDIO_STREAM_OUTPUT_CHANNELS);
            if (format_err != ESP_OK) return format_err;
            applied_volume = -1;
            ESP_LOGI(TAG, "mp3 frame: source_rate=%ld channels=%d output_samps=%d bitrate=%d",
                     (long)frame.samprate,
                     frame.nChans,
                     frame.outputSamps,
                     frame.bitrate);
        }

        /* 只有解码任务操作 codec，UI 仅发布目标音量。 */
        int volume=s_volume_percent;
        if(volume!=applied_volume) {
            bsp_audio_set_volume((uint8_t)volume);
            applied_volume=volume;
        }
        int mono_samples = 0;
        if (frame.nChans == 2) {
            mono_samples = frame.outputSamps / 2;
            for (int i = 0; i < mono_samples; i++) {
                int left = pcm[i * 2];
                int right = pcm[i * 2 + 1];
                pcm[i] = (int16_t)((left + right) / 2);
            }
        } else if (frame.nChans == 1) {
            mono_samples = frame.outputSamps;
        } else {
            ESP_LOGE(TAG, "unsupported mp3 channels: %d", frame.nChans);
            return ESP_ERR_NOT_SUPPORTED;
        }

        int64_t write_start = esp_timer_get_time();
        if (bsp_audio_write(pcm, (size_t)mono_samples * sizeof(int16_t)) != ESP_OK) {
            ESP_LOGE(TAG, "audio write failed: samples=%d", mono_samples);
            return ESP_FAIL;
        }
        fraction += (uint32_t)mono_samples * 1000U;
        s_elapsed_ms += fraction / current_rate;
        fraction %= current_rate;
        if (!s_pause_requested && !s_stop_requested) s_state = AUDIO_STREAM_PLAYING;
        int64_t now = esp_timer_get_time();
        int64_t write_us = now - write_start;
        if (write_us > max_write_us) max_write_us = write_us;
        frames++;
        if (now - report_us >= 5000000) {
            ESP_LOGI(TAG, "timing frames=%u pulls=%u bytes=%u buffered=%d queued=%u underruns=%u max_pull_us=%lld max_decode_us=%lld max_write_us=%lld free=%u",
                     frames, network_reads, network_bytes, bytes_left,
                     (unsigned)audio_download_available(download), underruns, (long long)max_read_us,
                     (long long)max_decode_us, (long long)max_write_us,
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT));
            report_us=now;frames=network_reads=network_bytes=0;max_read_us=max_decode_us=max_write_us=0;
        }
    }
}

static void audio_stream_task(void *arg)
{
    (void)arg;
    esp_err_t result = ESP_OK;
    uint8_t *input = NULL;
    int16_t *pcm = NULL;
    HMP3Decoder decoder = NULL;
    audio_download_t *download = NULL;

    result = audio_download_start(s_url, &download);
    if (result != ESP_OK) goto done;
    /* Finish the initial TLS handshake before allocating codec/DMA buffers. */
    while (!s_stop_requested &&
           !audio_stream_buffer_ready(audio_download_available(download), audio_download_finished(download)))
        vTaskDelay(pdMS_TO_TICKS(10));
    if (s_stop_requested) goto done;
    if (audio_download_finished(download) && audio_download_available(download) == 0) {
        result = audio_download_result(download);
        if (result == ESP_OK) result = ESP_ERR_INVALID_RESPONSE;
        goto done;
    }
    input = heap_caps_malloc(AUDIO_STREAM_INPUT_BYTES, MALLOC_CAP_8BIT);
    pcm = heap_caps_malloc(AUDIO_STREAM_PCM_SAMPLES * sizeof(int16_t), MALLOC_CAP_8BIT);
    decoder = MP3InitDecoder();
    if (input == NULL || pcm == NULL || decoder == NULL) {
        result = ESP_ERR_NO_MEM;
        goto done;
    }
    ESP_LOGI(TAG, "before audio init: free=%u largest=%u minimum=%u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    result = bsp_audio_init_playback();
    if (result != ESP_OK) goto done;
    ESP_LOGI(TAG, "after audio init: free=%u largest=%u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    s_state = AUDIO_STREAM_BUFFERING;
    result = decode_and_play(download, input, pcm, decoder);

done:
    s_extra = 0;
    audio_download_stop(download);
    if (s_stop_requested) result = ESP_OK;
    if (result != ESP_OK) {
        ESP_LOGE(TAG, "audio stream failed: %s", esp_err_to_name(result));
        s_state = AUDIO_STREAM_ERROR;
    } else {
        s_state = AUDIO_STREAM_STOPPED;
    }
    if (decoder) MP3FreeDecoder(decoder);
    free(input);
    free(pcm);
    memset(s_url,0,sizeof(s_url));
    bsp_audio_deinit();
    s_stop_requested = false;
    s_pause_requested = false;
    ESP_LOGI(TAG, "decoder stack minimum=%u", (unsigned)uxTaskGetStackHighWaterMark(NULL));
    s_running = false;
    vTaskDelete(NULL);
}

esp_err_t audio_stream_start(const char *url)
{
    if (url == NULL || url[0] == '\0') return ESP_ERR_INVALID_ARG;
    if (strlen(url) >= sizeof(s_url)) return ESP_ERR_INVALID_ARG;

    audio_stream_stop();
    if (s_running) return ESP_ERR_INVALID_STATE;
    strcpy(s_url, url);
    s_prefetch = false;
    s_stop_requested = false;
    s_pause_requested = false;
    s_elapsed_ms = 0;
    s_state = AUDIO_STREAM_BUFFERING;
    s_running = true;
    BaseType_t ok = xTaskCreate(audio_stream_task, "audio_stream", AUDIO_STREAM_TASK_STACK,
                                NULL, AUDIO_STREAM_TASK_PRIORITY, NULL);
    if (ok != pdPASS) {
        s_running = false;
        s_state = AUDIO_STREAM_ERROR;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t audio_stream_pause(void)
{
    audio_stream_state_t state = audio_stream_state();
    if ((state != AUDIO_STREAM_PLAYING && state != AUDIO_STREAM_BUFFERING) || !s_running)
        return ESP_ERR_INVALID_STATE;
    s_pause_requested = true;
    return ESP_OK;
}

esp_err_t audio_stream_resume(void)
{
    if (audio_stream_state() != AUDIO_STREAM_PAUSED || !s_running) return ESP_ERR_INVALID_STATE;
    s_pause_requested = false;
    return ESP_OK;
}

void audio_stream_stop(void)
{
    if (!s_running) {
        s_state = AUDIO_STREAM_STOPPED;
        return;
    }
    audio_stream_request_stop();
    for (int i = 0; i < 100 && s_running; i++) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (s_running) {
        ESP_LOGW(TAG, "audio stream stop timed out; task will clean up asynchronously");
        return;
    }
    s_state = AUDIO_STREAM_STOPPED;
    s_stop_requested = false;
    s_pause_requested = false;
}
#else
static audio_stream_state_t s_state = AUDIO_STREAM_STOPPED;
static uint32_t s_elapsed_ms;
static int s_volume_percent = 35;

static int clamp_volume(int percent)
{
    if (percent < 0) return 0;
    if (percent > 100) return 100;
    return percent;
}

esp_err_t audio_stream_start(const char *url)
{
    if (url == NULL || url[0] == '\0') return ESP_ERR_INVALID_ARG;
    s_elapsed_ms = 0;
    s_state = AUDIO_STREAM_ERROR;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t audio_stream_pause(void)
{
    return ESP_ERR_INVALID_STATE;
}

esp_err_t audio_stream_resume(void)
{
    return ESP_ERR_INVALID_STATE;
}

void audio_stream_stop(void)
{
    s_state = AUDIO_STREAM_STOPPED;
    s_elapsed_ms = 0;
}
#endif

uint32_t audio_stream_prefetch(bool enable)
{
#ifdef ESP_PLATFORM
    s_prefetch = enable;
    return s_extra;
#else
    (void)enable;
    return 0;
#endif
}

bool audio_stream_accepts_http_headers(int status_code, int64_t content_length)
{
    return (status_code == 200 || status_code == 206) && content_length != 0;
}

bool audio_stream_needs_refill(int buffered_bytes, bool decoder_needs_data)
{
    return buffered_bytes < 2048 || decoder_needs_data;
}

void audio_stream_request_stop(void)
{
#ifdef ESP_PLATFORM
    s_stop_requested = true;
#endif
    s_state = AUDIO_STREAM_STOPPED;
}

audio_stream_state_t audio_stream_state(void)
{
    // Pause is a request, not a decoder transition. Never overwrite a concurrent EOF or error.
    audio_stream_state_t state = s_state;
#ifdef ESP_PLATFORM
    if ((state == AUDIO_STREAM_PLAYING || state == AUDIO_STREAM_BUFFERING) && s_pause_requested)
        return AUDIO_STREAM_PAUSED;
#endif
    return state;
}

bool audio_stream_is_active(void)
{
#ifdef ESP_PLATFORM
    return s_running;
#else
    return s_state == AUDIO_STREAM_PLAYING || s_state == AUDIO_STREAM_PAUSED || s_state == AUDIO_STREAM_BUFFERING;
#endif
}

uint32_t audio_stream_elapsed_ms(void)
{
    return s_elapsed_ms;
}

int audio_stream_volume(void)
{
    return s_volume_percent;
}

esp_err_t audio_stream_set_volume(int percent)
{
    s_volume_percent = clamp_volume(percent);

    return ESP_OK;
}

int audio_stream_adjust_volume(int delta)
{
    (void)audio_stream_set_volume(s_volume_percent + delta);
    return s_volume_percent;
}
