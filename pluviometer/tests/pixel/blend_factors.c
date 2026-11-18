#include <gxt/gxt.h>

static void draw(void) {
    const GXBlendFactor src[8] = {GX_BL_ZERO,     GX_BL_ONE,         GX_BL_DSTCLR,   GX_BL_INVDSTCLR,
                                  GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_BL_DSTALPHA, GX_BL_INVDSTALPHA};
    const GXBlendFactor dst[8] = {GX_BL_ZERO,     GX_BL_ONE,         GX_BL_SRCCLR,   GX_BL_INVSRCCLR,
                                  GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_BL_DSTALPHA, GX_BL_INVDSTALPHA};
    for (int row = 0; row < 8; row++) {
        for (int col = 0; col < 8; col++) {
            const f32 x = 32.0f + col * 72.0f;
            const f32 y = 24.0f + row * 54.0f;
            GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
            gxt_rect(x, y, x + 66.0f, y + 48.0f, -0.5f, 60, 180, 90, 255);
            GXSetBlendMode(GX_BM_BLEND, src[row], dst[col], GX_LO_CLEAR);
            gxt_rect(x, y, x + 66.0f, y + 48.0f, -0.5f, 150, 80, 200, 128);
        }
    }
}

GXT_TEST(pixel, blend_factors);
