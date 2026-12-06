#include <gxt/gxt.h>

static void ramps(f32 y, int dither) {
    GXSetDither(dither ? GX_TRUE : GX_FALSE);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(20.0f, y, -0.5f);
    GXColor4u8(0, 0, 0, 255);
    GXPosition3f32(620.0f, y, -0.5f);
    GXColor4u8(255, 255, 255, 255);
    GXPosition3f32(620.0f, y + 40.0f, -0.5f);
    GXColor4u8(255, 255, 255, 255);
    GXPosition3f32(20.0f, y + 40.0f, -0.5f);
    GXColor4u8(0, 0, 0, 255);
    GXEnd();
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(20.0f, y + 40.0f, -0.5f);
    GXColor4u8(255, 60, 0, 255);
    GXPosition3f32(620.0f, y + 40.0f, -0.5f);
    GXColor4u8(0, 60, 255, 255);
    GXPosition3f32(620.0f, y + 80.0f, -0.5f);
    GXColor4u8(0, 60, 255, 255);
    GXPosition3f32(20.0f, y + 80.0f, -0.5f);
    GXColor4u8(255, 60, 0, 255);
    GXEnd();
}

static void draw(void) {
    GXSetPixelFmt(GX_PF_RGB565_Z16, GX_ZC_LINEAR);
    ramps(30.0f, 0);
    ramps(150.0f, 1);
    ramps(270.0f, 0);
    ramps(390.0f, 1);
}

GXT_TEST_NO_DISPLAY_LIST(pixel, format_rgb565);
