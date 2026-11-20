#include <gxt/gxt.h>

static void draw(void) {
    GXSetZMode(GX_TRUE, GX_LESS, GX_TRUE);
    for (int i = 0; i < 4; i++) {
        const f32 x = 20.0f + i * 150.0f;
        const f32 nears[4] = {0.0f, 0.25f, 0.5f, 0.0f};
        const f32 fars[4] = {1.0f, 0.75f, 1.0f, 0.5f};

        GXSetViewport(0.0f, 0.0f, GXT_WIDTH, GXT_HEIGHT, 0.0f, 1.0f);
        gxt_rect(x, 40.0f, x + 110.0f, 200.0f, -0.5f, 255, 0, 0, 255);

        GXSetViewport(0.0f, 0.0f, GXT_WIDTH, GXT_HEIGHT, nears[i], fars[i]);
        gxt_rect(x + 30.0f, 100.0f, x + 140.0f, 260.0f, -0.5f, 0, 255, 0, 255);
        gxt_rect(x + 60.0f, 160.0f, x + 140.0f, 320.0f, -0.9f, 0, 0, 255, 255);
    }
}

GXT_TEST(viewport, depth_range);
