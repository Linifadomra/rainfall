#include <gxt/gxt.h>

static void draw(void) {
    gxt_use_perspective();
    GXSetZMode(GX_TRUE, GX_LESS, GX_TRUE);
    const f32 depths[6] = {60.0f, 150.0f, 300.0f, 500.0f, 800.0f, 990.0f};
    const f32 gaps[4] = {0.05f, 0.01f, 0.002f, 0.0005f};
    for (int i = 0; i < 6; i++) {
        for (int j = 0; j < 4; j++) {
            f32 x = 20.0f + i * 100.0f;
            f32 y = 20.0f + j * 110.0f;
            f32 d = depths[i];
            gxt_view_rect(x, y, x + 70.0f, y + 90.0f, d, 255, 0, 0, 255);
            gxt_view_rect(x + 20.0f, y + 15.0f, x + 90.0f, y + 105.0f, d * (1.0f - gaps[j]), 0, 255, 0, 255);
        }
    }
}

GXT_TEST(pixel, depth_precision);
