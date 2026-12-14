#include <gxt/gxt.h>

static void row(f32 y, GXCompare c0, u8 ref0, GXAlphaOp op, GXCompare c1, u8 ref1, const u8* alphas) {
    GXSetAlphaCompare(c0, ref0, op, c1, ref1);
    for (int i = 0; i < 4; i++) {
        f32 x = 20.0f + i * 150.0f;
        gxt_rect(x, y, x + 110.0f, y + 90.0f, -0.5f, 255, 0, 0, alphas[i]);
    }
}

static void draw(void) {
    static const u8 a0[4] = {50, 100, 101, 200};
    static const u8 a1[4] = {50, 100, 150, 250};
    static const u8 a2[4] = {0, 1, 128, 255};
    static const u8 a3[4] = {64, 127, 128, 192};
    row(20.0f, GX_GREATER, 100, GX_AOP_AND, GX_ALWAYS, 0, a0);
    row(130.0f, GX_LESS, 100, GX_AOP_OR, GX_GREATER, 200, a1);
    row(240.0f, GX_NEQUAL, 1, GX_AOP_AND, GX_LEQUAL, 200, a2);
    row(350.0f, GX_GEQUAL, 128, GX_AOP_XOR, GX_LESS, 200, a3);
}

GXT_TEST(pixel, alpha_compare);
