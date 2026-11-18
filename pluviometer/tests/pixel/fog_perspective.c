#include <gxt/gxt.h>

static void draw(void) {
    gxt_use_perspective();
    GXColor fog = {0, 0, 255, 255};
    const GXFogType types[5] = {GX_FOG_PERSP_LIN, GX_FOG_PERSP_EXP, GX_FOG_PERSP_EXP2, GX_FOG_PERSP_REVEXP,
                                GX_FOG_PERSP_REVEXP2};
    const f32 depths[4] = {30.0f, 120.0f, 350.0f, 800.0f};
    for (int i = 0; i < 5; i++) {
        GXSetFog(types[i], 50.0f, 800.0f, 10.0f, 1000.0f, fog);
        for (int j = 0; j < 4; j++) {
            f32 x = 30.0f + i * 115.0f;
            f32 y = 30.0f + j * 110.0f;
            gxt_view_rect(x, y, x + 100.0f, y + 95.0f, depths[j], 255, 128, 0, 255);
        }
    }
}

GXT_TEST(pixel, fog_perspective);
