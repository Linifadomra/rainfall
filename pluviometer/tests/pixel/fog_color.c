#include <gxt/gxt.h>

static void draw(void) {
    gxt_use_perspective();
    GXColor black = {0, 0, 0, 255};
    const GXColor colors[5] = {{0, 0, 255, 255}, {255, 0, 0, 255}, {0, 255, 0, 255}, {255, 255, 255, 255}, {128, 40, 200, 255}};
    const f32 depths[4] = {30.0f, 150.0f, 300.0f, 600.0f};
    GXSetFog(GX_FOG_PERSP_LIN, 50.0f, 800.0f, 10.0f, 1000.0f, black);
    for (int i = 0; i < 5; i++) {
        GXSetFogColor(colors[i]);
        for (int j = 0; j < 4; j++) {
            const f32 x = 30.0f + i * 115.0f;
            const f32 y = 30.0f + j * 110.0f;
            gxt_view_rect(x, y, x + 100.0f, y + 95.0f, depths[j], 255, 128, 0, 255);
        }
    }
}

GXT_TEST(pixel, fog_color);
