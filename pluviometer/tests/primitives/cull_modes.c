#include <gxt/gxt.h>

static void tri(f32 x, f32 y, int reverse) {
    GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
    if (!reverse) {
        GXPosition3f32(x, y, -0.5f);
        GXColor4u8(255, 0, 0, 255);
        GXPosition3f32(x + 90.0f, y, -0.5f);
        GXColor4u8(255, 0, 0, 255);
        GXPosition3f32(x + 45.0f, y + 90.0f, -0.5f);
        GXColor4u8(255, 0, 0, 255);
    } else {
        GXPosition3f32(x, y, -0.5f);
        GXColor4u8(0, 255, 0, 255);
        GXPosition3f32(x + 45.0f, y + 90.0f, -0.5f);
        GXColor4u8(0, 255, 0, 255);
        GXPosition3f32(x + 90.0f, y, -0.5f);
        GXColor4u8(0, 255, 0, 255);
    }
    GXEnd();
}

static void draw(void) {
    const GXCullMode modes[4] = {GX_CULL_NONE, GX_CULL_FRONT, GX_CULL_BACK, GX_CULL_ALL};
    for (int i = 0; i < 4; i++) {
        GXSetCullMode(modes[i]);
        tri(20.0f + i * 150.0f, 40.0f, 0);
        tri(20.0f + i * 150.0f, 180.0f, 1);
    }
}

GXT_TEST(primitives, cull_modes);
