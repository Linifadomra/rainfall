#include <gxt/gxt.h>

static void draw(void) {
    gxt_use_perspective();
    GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
    GXPosition3f32(-40.0f, -30.0f, -5.0f);
    GXColor4u8(255, 0, 0, 255);
    GXPosition3f32(60.0f, -30.0f, -300.0f);
    GXColor4u8(0, 255, 0, 255);
    GXPosition3f32(0.0f, 80.0f, -150.0f);
    GXColor4u8(0, 0, 255, 255);
    GXEnd();

    GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
    GXPosition3f32(-300.0f, 100.0f, -200.0f);
    GXColor4u8(255, 255, 0, 255);
    GXPosition3f32(-100.0f, 100.0f, 50.0f);
    GXColor4u8(0, 255, 255, 255);
    GXPosition3f32(-200.0f, -100.0f, -100.0f);
    GXColor4u8(255, 0, 255, 255);
    GXEnd();

    GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
    GXPosition3f32(150.0f, 100.0f, -2000.0f);
    GXColor4u8(255, 255, 255, 255);
    GXPosition3f32(500.0f, 100.0f, -1500.0f);
    GXColor4u8(255, 128, 0, 255);
    GXPosition3f32(200.0f, -150.0f, -900.0f);
    GXColor4u8(0, 128, 255, 255);
    GXEnd();
}

GXT_TEST(primitives, near_clip);
