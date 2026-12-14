#include <gxt/gxt.h>

static void draw(void) {
    GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
    GXPosition3f32(320.0f, 80.0f, -0.5f);
    GXColor4u8(255, 0, 0, 255);
    GXPosition3f32(520.0f, 400.0f, -0.5f);
    GXColor4u8(0, 255, 0, 255);
    GXPosition3f32(120.0f, 400.0f, -0.5f);
    GXColor4u8(0, 0, 255, 255);
    GXEnd();
}

GXT_TEST(primitives, vertex_color_triangle);
