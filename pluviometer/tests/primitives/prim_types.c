#include <gxt/gxt.h>

static void draw(void) {
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(20.0f, 20.0f, -0.5f);
    GXColor4u8(255, 0, 0, 255);
    GXPosition3f32(120.0f, 20.0f, -0.5f);
    GXColor4u8(255, 0, 0, 255);
    GXPosition3f32(120.0f, 120.0f, -0.5f);
    GXColor4u8(255, 0, 0, 255);
    GXPosition3f32(20.0f, 120.0f, -0.5f);
    GXColor4u8(255, 0, 0, 255);
    GXEnd();

    GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, 4);
    GXPosition3f32(140.0f, 20.0f, -0.5f);
    GXColor4u8(0, 255, 0, 255);
    GXPosition3f32(140.0f, 120.0f, -0.5f);
    GXColor4u8(0, 255, 0, 255);
    GXPosition3f32(240.0f, 20.0f, -0.5f);
    GXColor4u8(0, 255, 0, 255);
    GXPosition3f32(240.0f, 120.0f, -0.5f);
    GXColor4u8(0, 255, 0, 255);
    GXEnd();

    GXBegin(GX_TRIANGLEFAN, GX_VTXFMT0, 6);
    GXPosition3f32(340.0f, 70.0f, -0.5f);
    GXColor4u8(0, 0, 255, 255);
    GXPosition3f32(290.0f, 20.0f, -0.5f);
    GXColor4u8(0, 0, 255, 255);
    GXPosition3f32(390.0f, 20.0f, -0.5f);
    GXColor4u8(0, 0, 255, 255);
    GXPosition3f32(390.0f, 120.0f, -0.5f);
    GXColor4u8(0, 0, 255, 255);
    GXPosition3f32(290.0f, 120.0f, -0.5f);
    GXColor4u8(0, 0, 255, 255);
    GXPosition3f32(290.0f, 20.0f, -0.5f);
    GXColor4u8(0, 0, 255, 255);
    GXEnd();

    GXBegin(GX_TRIANGLES, GX_VTXFMT0, 6);
    GXPosition3f32(440.0f, 20.0f, -0.5f);
    GXColor4u8(255, 255, 0, 255);
    GXPosition3f32(540.0f, 20.0f, -0.5f);
    GXColor4u8(255, 255, 0, 255);
    GXPosition3f32(440.0f, 120.0f, -0.5f);
    GXColor4u8(255, 255, 0, 255);
    GXPosition3f32(540.0f, 20.0f, -0.5f);
    GXColor4u8(255, 255, 0, 255);
    GXPosition3f32(540.0f, 120.0f, -0.5f);
    GXColor4u8(255, 255, 0, 255);
    GXPosition3f32(440.0f, 120.0f, -0.5f);
    GXColor4u8(255, 255, 0, 255);
    GXEnd();

    GXSetLineWidth(24, GX_TO_ZERO);
    GXBegin(GX_LINES, GX_VTXFMT0, 2);
    GXPosition3f32(20.0f, 220.0f, -0.5f);
    GXColor4u8(255, 255, 255, 255);
    GXPosition3f32(300.0f, 220.0f, -0.5f);
    GXColor4u8(255, 255, 255, 255);
    GXEnd();

    GXSetLineWidth(24, GX_TO_ZERO);
    GXBegin(GX_LINESTRIP, GX_VTXFMT0, 3);
    GXPosition3f32(20.0f, 300.0f, -0.5f);
    GXColor4u8(0, 255, 255, 255);
    GXPosition3f32(200.0f, 300.0f, -0.5f);
    GXColor4u8(0, 255, 255, 255);
    GXPosition3f32(200.0f, 400.0f, -0.5f);
    GXColor4u8(0, 255, 255, 255);
    GXEnd();

    GXSetPointSize(48, GX_TO_ZERO);
    GXBegin(GX_POINTS, GX_VTXFMT0, 2);
    GXPosition3f32(400.0f, 220.0f, -0.5f);
    GXColor4u8(255, 128, 0, 255);
    GXPosition3f32(500.0f, 220.0f, -0.5f);
    GXColor4u8(255, 0, 128, 255);
    GXEnd();
}

GXT_TEST(primitives, prim_types);
