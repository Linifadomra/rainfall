#include <gxt/gxt.h>

static void content(void) {
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(0.0f, 0.0f, -0.5f);
    GXColor4u8(255, 60, 60, 255);
    GXPosition3f32(640.0f, 0.0f, -0.5f);
    GXColor4u8(60, 255, 60, 255);
    GXPosition3f32(640.0f, 480.0f, -0.5f);
    GXColor4u8(60, 60, 255, 255);
    GXPosition3f32(0.0f, 480.0f, -0.5f);
    GXColor4u8(255, 255, 60, 255);
    GXEnd();
    for (int i = 0; i < 24; i++) {
        gxt_rect(0.0f, (f32)(i * 20), 640.0f, (f32)(i * 20 + 2), -0.4f, 0, 0, 0, 255);
    }
}

static void draw(void) {
    GXSetViewport(20.0f, 40.0f, 180.0f, 150.0f, 0.0f, 1.0f);
    content();

    GXSetViewportJitter(220.0f, 40.0f, 180.0f, 150.0f, 0.0f, 1.0f, 0);
    content();

    GXSetViewportJitter(420.0f, 40.0f, 180.0f, 150.0f, 0.0f, 1.0f, 1);
    content();

    GXSetViewportJitter(20.0f, 260.0f, 180.0f, 150.0f, 0.0f, 1.0f, 1);
    content();

    GXSetViewport(0.0f, 0.0f, GXT_WIDTH, GXT_HEIGHT, 0.0f, 1.0f);
}

GXT_TEST_NO_DISPLAY_LIST(efb, viewport_jitter);
