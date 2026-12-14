#include <gxt/gxt.h>

static void draw(void) {
    GXColor fog = {0, 0, 255, 255};
    const GXFogType types[5] = {GX_FOG_ORTHO_LIN, GX_FOG_ORTHO_EXP, GX_FOG_ORTHO_EXP2, GX_FOG_ORTHO_REVEXP,
                                GX_FOG_ORTHO_REVEXP2};
    const f32 depths[4] = {-0.1f, -0.4f, -0.7f, -0.95f};
    for (int i = 0; i < 5; i++) {
        GXSetFog(types[i], 0.0f, 1.0f, 0.0f, 1.0f, fog);
        for (int j = 0; j < 4; j++) {
            f32 x = 30.0f + i * 115.0f;
            f32 y = 30.0f + j * 110.0f;
            gxt_rect(x, y, x + 100.0f, y + 95.0f, depths[j], 255, 128, 0, 255);
        }
    }
}

GXT_TEST(pixel, fog);
