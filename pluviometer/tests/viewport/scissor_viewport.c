#include <gxt/gxt.h>

static void draw(void) {
    GXSetScissor(100, 100, 200, 150);
    gxt_rect(0.0f, 0.0f, 640.0f, 480.0f, -0.5f, 255, 255, 255, 255);

    GXSetScissor(0, 0, GXT_WIDTH, GXT_HEIGHT);
    GXSetViewport(360.0f, 300.0f, 200.0f, 150.0f, 0.0f, 1.0f);
    GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
    GXPosition3f32(0.0f, 0.0f, -0.5f);
    GXColor4u8(255, 0, 0, 255);
    GXPosition3f32(640.0f, 0.0f, -0.5f);
    GXColor4u8(0, 255, 0, 255);
    GXPosition3f32(0.0f, 480.0f, -0.5f);
    GXColor4u8(0, 0, 255, 255);
    GXEnd();
}

GXT_TEST(viewport, scissor_viewport);
