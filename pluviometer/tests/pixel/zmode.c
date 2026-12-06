#include <gxt/gxt.h>

static void column(f32 x, GXCompare func, f32 zFront, f32 zNew, u8 r, u8 g, u8 b) {
    GXSetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
    gxt_rect(x, 20.0f, x + 90.0f, 110.0f, zFront, 255, 0, 0, 255);
    GXSetZMode(GX_TRUE, func, GX_TRUE);
    gxt_rect(x + 20.0f, 50.0f, x + 90.0f, 140.0f, zNew, r, g, b, 255);
}

static void draw(void) {
    const GXCompare funcs[6] = {GX_LESS, GX_LEQUAL, GX_GREATER, GX_EQUAL, GX_NEVER, GX_ALWAYS};
    for (int i = 0; i < 6; i++) {
        column(20.0f + i * 100.0f, funcs[i], -0.5f, -0.3f, 0, 255, 0);
        column(20.0f + i * 100.0f, funcs[i], -0.5f, -0.7f, 0, 0, 255);
        column(20.0f + i * 100.0f, funcs[i], -0.5f, -0.5f, 255, 255, 0);
    }
    GXSetZMode(GX_TRUE, GX_ALWAYS, GX_FALSE);
    gxt_rect(20.0f, 300.0f, 110.0f, 390.0f, -0.5f, 255, 0, 0, 255);
    GXSetZMode(GX_TRUE, GX_LESS, GX_TRUE);
    gxt_rect(40.0f, 320.0f, 130.0f, 410.0f, -0.9f, 0, 255, 0, 255);
    gxt_rect(60.0f, 340.0f, 150.0f, 430.0f, -0.7f, 0, 0, 255, 255);
    GXSetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
    gxt_rect(200.0f, 300.0f, 290.0f, 390.0f, -0.5f, 255, 255, 255, 255);
    GXSetZMode(GX_TRUE, GX_ALWAYS, GX_FALSE);
    gxt_rect(220.0f, 320.0f, 310.0f, 410.0f, -0.9f, 128, 128, 128, 255);
    GXSetZMode(GX_TRUE, GX_GREATER, GX_FALSE);
    gxt_rect(240.0f, 340.0f, 330.0f, 430.0f, -0.1f, 255, 0, 255, 255);
}

GXT_TEST(pixel, zmode);
