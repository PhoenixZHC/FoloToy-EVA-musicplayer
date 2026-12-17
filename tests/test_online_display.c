#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "eva_paint.h"

static uint16_t frame[320][240];
static unsigned submits;
static void output(int y, const uint16_t *p) {
    assert(y >= 0 && y <= 310 && y % 10 == 0);
    memcpy(frame[y], p, 240 * 10 * 2);
    submits++;
}

static int phase;
static void scene(void) {
    eva_top(85);
    eva_paint_home(phase, 0);
    eva_box(-4, 315, 9, 8, EVA_BLACK, EVA_PINK);
    eva_text(233, 315, 16, 16, 0, EVA_ORANGE, "我");
}
int main(void) {
    assert(eva_width("听歌", 16) == 32);
    assert(eva_width("♪星の街 서울", 16) > 80);
    eva_present(scene, output);
    assert(submits == 32);
    assert(frame[14][4] == EVA_ORANGE && frame[106][8] == EVA_ORANGE);
    assert(frame[315][0] == EVA_PINK);
    eva_present(scene, output);
    assert(submits == 32);
    phase = 1;
    eva_present(scene, output);
    assert(submits > 32 && submits < 49);
    puts("OK: RGB565, clipping, unchanged tiles, carousel invalidation");
}
