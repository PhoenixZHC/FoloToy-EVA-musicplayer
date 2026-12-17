#include "eva_paint.h"
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#include "esp_rom_crc.h"
extern const uint8_t assets[] asm("_binary_online_bin_start");
#else
#define DMA_ATTR
extern const uint8_t assets[];
#endif

// 单一绘制任务。只有发生变化的块才换缓冲，提交下一块前驱动等待上一次完成。
static DMA_ATTR uint16_t tiles[2][2400];
static uint32_t checks[32], valid;
static uint32_t scrolling;
static bool aborted;
static int top, buffer;
void eva_abort_present(void) {
    aborted = true;
    eva_invalidate();
}
uint32_t eva_scroll_tiles(void) { return scrolling; }
static uint16_t *dst;
static int minimum(int a, int b) { return a < b ? a : b; }
static int maximum(int a, int b) { return a > b ? a : b; }
int eva_tile(void) { return top; }
void eva_invalidate(void) { valid = 0; }
void eva_present(void (*draw)(void), void (*output)(int, const uint16_t *)) {
    eva_present_mask(UINT32_MAX, draw, output);
}
void eva_present_mask(uint32_t mask, void (*draw)(void), void (*output)(int, const uint16_t *)) {
    aborted = false;
    mask |= ~valid;
    scrolling &= ~mask;
    for (int i = 0; i < 32 && !aborted; i++) {
        if (!(mask & (1u << i)))
            continue;
        top = i * 10;
        dst = tiles[buffer];
        memset(dst, 0, sizeof(tiles[0]));
        draw();
#ifdef ESP_PLATFORM
        uint32_t sum = esp_rom_crc32_le(0, (uint8_t *)dst, sizeof(tiles[0]));
#else
        uint32_t sum = 2166136261U;
        for (int j = 0; j < 2400; j++)
            sum = (sum ^ dst[j]) * 16777619U;
#endif
        if ((valid & (1U << i)) && checks[i] == sum)
            continue;
        checks[i] = sum;
        valid |= 1U << i;
        output(top, dst);
        buffer ^= 1;
    }
}
void eva_fill(int x, int y, int w, int h, uint16_t c) {
    int end = minimum(240, x + w), bottom = minimum(top + 10, y + h);
    x = maximum(0, x);
    for (int r = maximum(y, top); r < bottom; r++)
        for (int i = x; i < end; i++)
            dst[(r - top) * 240 + i] = c;
}
void eva_box(int x, int y, int w, int h, uint16_t bg, uint16_t line) {
    if (y >= top + 10 || y + h <= top)
        return;
    eva_fill(x, y, w, h, line);
    eva_fill(x + 1, y + 1, w - 2, h - 2, bg);
}
void eva_pixels(int x, int y, int w, int h, const void *p) {
    int left = maximum(0, x), right = minimum(240, x + w);
    if (left >= right || !p)
        return;
    for (int r = maximum(top, y); r < minimum(top + 10, y + h); r++)
        memcpy(dst + (r - top) * 240 + left, (const uint8_t *)p + 2 * ((r - y) * w + left - x),
               2 * (right - left));
}
void eva_bitmap(int x, int y, int offset, int w, int h) { eva_pixels(x, y, w, h, assets + offset); }
typedef struct {
    int offset, w, h;
} sprite;
static void picture(int x, int y, sprite a) { eva_bitmap(x, y, a.offset, a.w, a.h); }
static const uint8_t *glyph(const char **ptr) {
    const unsigned char *p = (const unsigned char *)*ptr;
    unsigned c = *p++;
    int n = c < 128 ? 0 : c < 194 ? -1 : c < 224 ? 1 : c < 240 ? 2 : c < 245 ? 3 : -1;
    if (n < 0)
        c = '?';
    if (n > 0)
        c &= 127 >> (n + 1);
    while (n-- > 0) {
        if ((*p & 192) != 128) {
            c = '?';
            break;
        }
        c = (c << 6) | (*p++ & 63);
    }
    *ptr = (const char *)p;
    static const struct {
        unsigned lo, hi, start;
    } runs[] = EV_RANGES;
    for (unsigned i = 0; i < sizeof(runs) / sizeof(*runs); i++)
        if (c >= runs[i].lo && c <= runs[i].hi)
            return assets + runs[i].start + 65 * (c - runs[i].lo);
    return assets + runs[0].start + 65 * ('?' - 32);
}
int eva_width(const char *s, int size) {
    int w = 0;
    while (s && *s)
        w += (*glyph(&s) * size + 8) / 16;
    return w;
}
static uint16_t mix(uint16_t a, uint16_t b, int v) {
    if (v == 3)
        return b;
    int u = 3 - v;
    return (((a >> 11) * u + (b >> 11) * v) / 3 << 11) |
           ((((a >> 5) & 63) * u + ((b >> 5) & 63) * v) / 3 << 5) | (((a & 31) * u + (b & 31) * v) / 3);
}
static void draw_text_clipped(int left, int cy, int width, int size, int pos, uint16_t c, const char *s,
                              int clip_top, int clip_end) {
    int y = cy - size / 2, right = minimum(240, left + width);
    if (top >= y + size || top + 10 <= y)
        return;
    while (s && *s && pos < right) {
        const uint8_t *g = glyph(&s);
        for (int r = maximum(maximum(y, top), clip_top); r < minimum(minimum(y + size, top + 10), clip_end); r++) {
            const uint8_t *row = g + 1 + 4 * ((r - y) * 16 / size);
            for (int x = maximum(maximum(0, left), pos); x < minimum(pos + size, right); x++) {
                int j = (x - pos) * 16 / size, v = (row[j / 4] >> (6 - j % 4 * 2)) & 3;
                uint16_t *pixel = dst + (r - top) * 240 + x;
                if (v)
                    *pixel = mix(*pixel, c, v);
            }
        }
        pos += (*g * size + 8) / 16;
    }
}
static void draw_text(int left, int cy, int width, int size, int pos, uint16_t c, const char *s) {
    draw_text_clipped(left, cy, width, size, pos, c, s, 0, 320);
}
void eva_lyric_text(int y, int size, uint16_t color, const char *text) {
    if (y - size / 2 >= top + 10 || y + size / 2 <= top)
        return;
    int x = 15 + maximum(0, 210 - eva_width(text, size)) / 2;
    draw_text_clipped(15, y, 210, size, x, color, text, 199, 254);
}
void eva_text(int x, int y, int w, int sz, int align, uint16_t c, const char *s) {
    if (y - sz / 2 >= top + 10 || y + sz / 2 < top)
        return;
    int d = align ? maximum(0, w - eva_width(s, sz)) : 0;
    draw_text(x, y, w, sz, x + (align == 1 ? d / 2 : d), c, s);
}
void eva_scroll(int x, int y, int w, int sz, uint16_t c, const char *s, unsigned tick) {
    if (y - sz / 2 >= top + 10 || y + sz / 2 < top)
        return;
    int all = eva_width(s, sz);
    if (all > w)
        scrolling |= 1u << (top / 10);
    int shift = all > w ? maximum(0, (int)(tick / 40 % (all + 48)) - 24) : 0;
    draw_text(x, y, w, sz, x - shift, c, s);
    if (shift)
        draw_text(x, y, w, sz, x - shift + all + 24, c, s);
}
void eva_top(int battery) {
    static const sprite bats[] = {{EV_BAT0}, {EV_BAT1}, {EV_BAT2}, {EV_BAT3}};
    eva_box(4, 14, 132, 34, EVA_GREEN, EVA_ORANGE);
    eva_bitmap(8, 18, EV_TITLE);
    eva_box(142, 12, 94, 44, 0, EVA_ORANGE);
    picture(144, 14, bats[battery <= 0 ? 0 : battery <= 33 ? 1 : battery <= 66 ? 2 : 3]);
}
void eva_controls(const char *const *labels, int n, int active) {
    static const sprite buttons[][2] = {{{EV_BTN0_0}, {EV_BTN0_1}},
                                        {{EV_BTN1_0}, {EV_BTN1_1}},
                                        {{EV_BTN2_0}, {EV_BTN2_1}},
                                        {{EV_BTN3_0}, {EV_BTN3_1}}};
    if (top < 250)
        return;
    eva_box(3, 258, 234, 45, EVA_GREEN, EVA_ORANGE);
    for (int i = 0; i < n; i++) {
        int x = 5 + 236 * i / n, w = 236 * (i + 1) / n - 236 * i / n - 7;
        eva_box(x, 266, w, 30, i == active ? EVA_PINK : 0, EVA_ORANGE);
        if (labels)
            eva_text(x, 281, w, 16, 1, EVA_ORANGE, labels[i]);
        else {
            sprite a = buttons[i][i == active];
            picture(x + (w - a.w) / 2, 266 + (30 - a.h) / 2, a);
        }
    }
    eva_fill(3, 313, 234, 2, EVA_GREEN);
}
void eva_paint_home(int i, int shift) {
    static const sprite icons[] = {{EV_ICON0}, {EV_ICON1}, {EV_ICON2}};
    static const sprite marks[] = {{EV_MARK0}, {EV_MARK1}, {EV_MARK2}};
    static const sprite names[] = {{EV_NAME0}, {EV_NAME1}, {EV_NAME2}};
    static const char *const title[] = {"听歌", "电台", "设置"}, *const keys[] = {"上一个", "OK 进入",
                                                                                  "下一个"};
    eva_bitmap(9, 57, EV_HOME);
    eva_box(142, 63, 94, 30, 0, EVA_ORANGE);
    eva_text(142, 78, 94, 16, 1, EVA_ORANGE, "主菜单");
    eva_box(8, 106, 224, 96, 0, EVA_ORANGE);
    eva_box(4, 206, 232, 46, 0, EVA_ORANGE);
    for (int n = 0; n < (shift ? 2 : 1); n++) {
        int j = (i + (n ? (shift > 0 ? 2 : 1) : 0)) % 3;
        int dx = shift + (n ? (shift > 0 ? -240 : 240) : 0);
        picture(79 + dx, 108, icons[j]);
        eva_text(4 + dx, 220, 232, 20, 1, EVA_ORANGE, title[j]);
        picture((240 - names[j].w) / 2 + dx, 235, names[j]);
    }
    if (shift) {
        for (int edge = 0; edge < 2; edge++) {
            eva_fill(edge ? 232 : 0, 107, 8, 94, 0);
            eva_fill(edge ? 231 : 8, 107, 1, 94, EVA_ORANGE);
            eva_fill(edge ? 236 : 0, 207, 4, 44, 0);
            eva_fill(edge ? 235 : 4, 207, 1, 44, EVA_ORANGE);
        }
    }
    picture(97, 192, marks[i]);
    eva_bitmap(20, 136, EV_LEFT);
    eva_bitmap(188, 136, EV_RIGHT);
    eva_controls(keys, 3, 1);
}
void eva_time(int x, int s) {
    static const sprite digits[] = {{EV_NUM0}, {EV_NUM1}, {EV_NUM2}, {EV_NUM3}, {EV_NUM4},
                                    {EV_NUM5}, {EV_NUM6}, {EV_NUM7}, {EV_NUM8}, {EV_NUM9}};
    s = minimum(5999, maximum(0, s));
    const int a[] = {s / 600, s / 60 % 10, s / 10 % 6, s % 10};
    for (int i = 0; i < 4; i++)
        picture(x + i * 15 + (i > 1 ? 8 : 0), 160, digits[a[i]]);
    eva_fill(x + 30, 166, 3, 3, EVA_ORANGE);
    eva_fill(x + 30, 175, 3, 3, EVA_ORANGE);
}
void eva_volume(int percent) {
    eva_box(11, 110, 218, 84, 0, EVA_ORANGE);
    eva_box(14, 113, 212, 78, 0, EVA_ORANGE);
    eva_bitmap(21, 120, EV_VOL);
    char s[5] = {'0' + percent / 100, '0' + percent / 10 % 10, '0' + percent % 10, '%', 0};
    eva_text(150, 141, 65, 20, 2, EVA_ORANGE, s + (percent < 100) + (percent < 10));
    for (int i = 0; i < 20; i++)
        eva_fill(21 + i * 10, 169, 8, 13, i >= percent / 5 ? EVA_GREEN : i >= 16 ? EVA_PINK : EVA_ORANGE);
}
