#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// 原地合并 IDAT，输入用完后不再保留。仅接受 60×60 或 48×48 非交错缩略图。
// 成功时交付 3600 个 RGB565 像素，由调用者 free。失败时输出 NULL。
bool music_cover_png(uint8_t *png, size_t length, uint16_t **out);
