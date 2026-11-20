#include <gxt/gxt.h>

static void draw(void) {
    for (int i = 0; i < 2; i++) {
        const f32 x = 40.0f + i * 300.0f;
        GXSetZCompLoc(i == 0 ? GX_TRUE : GX_FALSE);

        GXSetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
        GXSetAlphaCompare(GX_GREATER, 128, GX_AOP_AND, GX_ALWAYS, 0);
        gxt_rect(x, 60.0f, x + 200.0f, 260.0f, -0.3f, 255, 0, 0, 40);

        GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
        GXSetZMode(GX_TRUE, GX_LESS, GX_TRUE);
        gxt_rect(x + 60.0f, 120.0f, x + 260.0f, 320.0f, -0.6f, 0, 255, 0, 255);
    }
}

GXT_TEST(pixel, z_comp_loc);
