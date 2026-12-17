#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "online_assets/online.h"

enum { EVA_BLACK = 0, EVA_ORANGE = 0xfc40, EVA_GREEN = 0x5b86, EVA_PINK = 0xe809 };
void eva_present(void (*draw)(void), void (*output)(int, const uint16_t *));
void eva_invalidate(void);
void eva_present_mask(uint32_t mask, void (*draw)(void), void (*output)(int, const uint16_t *));
void eva_abort_present(void);
uint32_t eva_scroll_tiles(void);
void eva_top(int battery);
void eva_paint_home(int index, int shift);
void eva_box(int x, int y, int w, int h, uint16_t bg, uint16_t line);
void eva_fill(int x, int y, int w, int h, uint16_t color);
void eva_text(int x, int y, int width, int size, int align, uint16_t color, const char *text);
void eva_lyric_text(int y, int size, uint16_t color, const char *text);
void eva_scroll(int x, int y, int width, int size, uint16_t color, const char *text, unsigned tick);
int eva_width(const char *text, int size);
void eva_bitmap(int x, int y, int offset, int width, int height);
void eva_pixels(int x, int y, int width, int height, const void *pixels);
void eva_controls(const char *const *labels, int count, int active);
void eva_time(int x, int seconds);
void eva_volume(int percent);
int eva_tile(void);
