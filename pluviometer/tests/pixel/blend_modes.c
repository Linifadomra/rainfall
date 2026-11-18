#include <gxt/gxt.h>

static void layer(f32 x, u8 r, u8 g, u8 b, u8 a, GXBlendMode mode, GXBlendFactor src, GXBlendFactor dst, GXLogicOp op) {
    GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    gxt_rect(x, 100.0f, x + 90.0f, 200.0f, -0.5f, 200, 100, 50, 255);
    GXSetBlendMode(mode, src, dst, op);
    gxt_rect(x, 100.0f, x + 90.0f, 200.0f, -0.5f, r, g, b, a);
}

static void draw(void) {
    layer(20.0f, 0, 0, 255, 128, GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    layer(130.0f, 100, 100, 100, 255, GX_BM_BLEND, GX_BL_ONE, GX_BL_ONE, GX_LO_CLEAR);
    layer(240.0f, 50, 50, 50, 255, GX_BM_SUBTRACT, GX_BL_ONE, GX_BL_ONE, GX_LO_CLEAR);
    layer(350.0f, 240, 15, 170, 255, GX_BM_LOGIC, GX_BL_ONE, GX_BL_ZERO, GX_LO_XOR);
    layer(460.0f, 128, 128, 128, 255, GX_BM_BLEND, GX_BL_DSTCLR, GX_BL_ZERO, GX_LO_CLEAR);
    GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    gxt_rect(20.0f, 260.0f, 110.0f, 360.0f, -0.5f, 200, 100, 50, 255);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_INVDSTCLR, GX_BL_ONE, GX_LO_CLEAR);
    gxt_rect(20.0f, 260.0f, 110.0f, 360.0f, -0.5f, 60, 60, 60, 255);
    GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    gxt_rect(130.0f, 260.0f, 220.0f, 360.0f, -0.5f, 200, 100, 50, 255);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_ZERO, GX_BL_SRCCLR, GX_LO_CLEAR);
    gxt_rect(130.0f, 260.0f, 220.0f, 360.0f, -0.5f, 128, 200, 255, 255);
}

GXT_TEST(pixel, blend_modes);
