#include "music_cover_png.h"
#include <stdlib.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "miniz.h"
#include "esp_rom_crc.h"
#ifdef EVA_DEVICE_TEST
#include "esp_log.h"
#include "esp_heap_caps.h"
#define PNG_LOG(...) ESP_LOGI("artwork", __VA_ARGS__)
#endif
#else
#include <zlib.h>
#endif
#ifndef PNG_LOG
#define PNG_LOG(...) ((void)0)
#endif

static uint32_t big32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint32_t checksum(const uint8_t *p, size_t n) {
#ifdef ESP_PLATFORM
    return esp_rom_crc32_le(0, p, n);
#else
    return crc32(0, p, n);
#endif
}

static bool expand(const uint8_t *data, size_t len, uint8_t *out, size_t capacity) {
#ifdef ESP_PLATFORM
    tinfl_decompressor *state = malloc(sizeof(*state));
    if (!state) {
        PNG_LOG("inflate out of memory need=%u largest=%u", (unsigned)sizeof(*state),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
        return false;
    }
    tinfl_init(state);
    size_t used = len, produced = capacity;
    tinfl_status result = tinfl_decompress(state, data, &used, out, out, &produced,
        TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    free(state);
    PNG_LOG("inflate result=%d input=%u/%u output=%u/%u", result, (unsigned)used, (unsigned)len,
            (unsigned)produced, (unsigned)capacity);
    return result == TINFL_STATUS_DONE && used == len && produced == capacity;
#else
    uLongf produced = capacity;
    uLong used = len;
    return uncompress2(out, &produced, data, &used) == Z_OK && used == len && produced == capacity;
#endif
}

static int paeth(int a, int b, int c) {
    int da = abs(b - c), db = abs(a - c), dc = abs(a + b - 2 * c);
    return da <= db && da <= dc ? a : db <= dc ? b : c;
}

bool music_cover_png(uint8_t *png, size_t length, uint16_t **out) {
    if (!out) return false;
    *out = NULL;
    if (!png || length < 57 || length > 16384 ||
        memcmp(png, "\x89PNG\r\n\x1a\n", 8)) return false;
    size_t pos = 8, compressed = 0;
    unsigned channels = 0, side = 0;
    bool ended = false, after_data = false;
    while (length - pos >= 12) {
        size_t n = big32(png + pos);
        const uint8_t *type = png + pos + 4, *data = type + 4;
        if (n > length - pos - 12 || checksum(type, n + 4) != big32(data + n)) {
            PNG_LOG("chunk validation failed at %u", (unsigned)pos);
            return false;
        }
        if (!memcmp(type, "IHDR", 4)) {
            if (pos != 8 || n != 13) return false;
            side = big32(data);
            if ((side != 60 && side != 48) || big32(data + 4) != side ||
                data[8] != 8 || (data[9] != 2 && data[9] != 6) || data[10] || data[11] || data[12])
                return false;
            channels = data[9] == 2 ? 3 : 4;
        } else if (!channels) {
            return false;
        } else if (!memcmp(type, "IDAT", 4)) {
            if (after_data) return false;
            memmove(png + compressed, data, n);
            compressed += n;
        } else if (!memcmp(type, "IEND", 4)) {
            ended = n == 0 && pos + 12 == length;
            break;
        } else {
            if (!(type[0] & 32) && memcmp(type, "PLTE", 4)) return false;
            if (compressed) after_data = true;
        }
        pos += n + 12;
    }
    if (!ended || !compressed) return false;
    size_t stride = side * channels + 1, size = stride * side;
    uint8_t *raw = malloc(size < 7200 ? 7200 : size);
    if (!raw) {
        PNG_LOG("PNG out of memory need=%u largest=%u", (unsigned)size,
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
        return false;
    }
    bool ok = expand(png, compressed, raw, size);
    for (unsigned y = 0; ok && y < side; y++) {
        uint8_t *row = raw + y * stride + 1;
        unsigned filter = row[-1];
        if (filter > 4) {
            ok = false;
            break;
        }
        uint8_t *up = y ? row - stride : NULL;
        for (unsigned i = 0; i < stride - 1; i++) {
            int a = i >= channels ? row[i - channels] : 0;
            int b = up ? up[i] : 0;
            int c = up && i >= channels ? up[i - channels] : 0;
            if (filter == 1) row[i] += a;
            if (filter == 2) row[i] += b;
            if (filter == 3) row[i] += (a + b) / 2;
            if (filter == 4) row[i] += paeth(a, b, c);
        }
    }
    if (!ok) {
        free(raw);
        return false;
    }
    // 上一行会参与滤波，全部还原后再就地压成 RGB565。写指针始终落后于读指针。
    uint16_t *pixels = (uint16_t *)raw;
    for (unsigned y = 0; y < side; ++y) {
        const uint8_t *row = raw + y * stride + 1;
        for (unsigned x = 0; x < side; x++) {
            const uint8_t *rgb = row + channels * x;
            unsigned alpha = channels == 4 ? rgb[3] : 255;
            unsigned r = rgb[0] * alpha / 255, g = rgb[1] * alpha / 255, b = rgb[2] * alpha / 255;
            pixels[y * side + x] = (uint16_t)(((r & 248) << 8) | ((g & 252) << 3) | (b >> 3));
        }
    }
    // 反向放大时源序号始终不大于目的序号，不覆盖后续仍需读取的像素。
    if (side < 60)
        for (int y = 59; y >= 0; --y)
            for (int x = 59; x >= 0; --x)
                pixels[y * 60 + x] = pixels[(y * side / 60) * side + x * side / 60];
    uint16_t *compact = realloc(raw, 3600 * sizeof(*pixels));
    *out = compact ? compact : pixels;
    return true;
}
