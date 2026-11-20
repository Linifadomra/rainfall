#include <gxt/gxt.h>

static void cell(int index, int enabled, u8 value, GXBlendFactor src, GXBlendFactor dst) {
    const f32 x = 20.0f + (index % 4) * 155.0f;
    const f32 y = 30.0f + (index / 4) * 150.0f;
    GXSetPixelFmt(GX_PF_RGBA6_Z24, GX_ZC_LINEAR);
    GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    GXSetDstAlpha(enabled ? GX_ENABLE : GX_DISABLE, value);
    gxt_rect(x, y, x + 140.0f, y + 130.0f, -0.5f, 200, 90, 40, 120);

    GXSetDstAlpha(GX_DISABLE, 0);
    GXSetBlendMode(GX_BM_BLEND, src, dst, GX_LO_CLEAR);
    gxt_rect(x, y, x + 140.0f, y + 130.0f, -0.5f, 30, 80, 240, 255);
}

static void draw(void) {
    cell(0, 1, 128, GX_BL_DSTALPHA, GX_BL_INVDSTALPHA);
    cell(1, 1, 64, GX_BL_DSTALPHA, GX_BL_INVDSTALPHA);
    cell(2, 1, 255, GX_BL_DSTALPHA, GX_BL_INVDSTALPHA);
    cell(3, 1, 0, GX_BL_INVDSTALPHA, GX_BL_DSTALPHA);
    cell(4, 0, 0, GX_BL_DSTALPHA, GX_BL_INVDSTALPHA);
    cell(5, 0, 0, GX_BL_INVDSTALPHA, GX_BL_DSTALPHA);
    cell(6, 1, 200, GX_BL_ONE, GX_BL_DSTALPHA);
    cell(7, 1, 100, GX_BL_DSTALPHA, GX_BL_ONE);
}

GXT_TEST_NO_DISPLAY_LIST(pixel, dst_alpha);
