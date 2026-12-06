#include <gxt/gxt.h>

static void line(f32 x0, f32 y0, f32 x1, f32 y1, u8 r, u8 g, u8 b) {
    GXBegin(GX_LINES, GX_VTXFMT0, 2);
    GXPosition3f32(x0, y0, -0.5f);
    GXColor4u8(r, g, b, 255);
    GXPosition3f32(x1, y1, -0.5f);
    GXColor4u8(r, g, b, 255);
    GXEnd();
}

static void point(f32 x, f32 y, u8 r, u8 g, u8 b) {
    GXBegin(GX_POINTS, GX_VTXFMT0, 1);
    GXPosition3f32(x, y, -0.5f);
    GXColor4u8(r, g, b, 255);
    GXEnd();
}

static void draw(void) {
    const u8 widths[4] = {6, 12, 24, 48};
    for (int i = 0; i < 4; i++) {
        const f32 y = 40.0f + i * 40.0f;
        GXSetLineWidth(widths[i], GX_TO_ZERO);
        line(20.0f, y, 300.0f, y, 255, 255, 255);
        line(340.0f + i * 70.0f, 20.0f, 340.0f + i * 70.0f, 200.0f, 255, 200, 0);
        line(20.0f, 220.0f + i * 50.0f, 300.0f, 260.0f + i * 50.0f, 0, 220, 255);
    }

    const GXTexOffset offsets[4] = {GX_TO_ZERO, GX_TO_SIXTEENTH, GX_TO_EIGHTH, GX_TO_ONE};
    for (int i = 0; i < 4; i++) {
        GXSetLineWidth(24, offsets[i]);
        line(340.0f + i * 70.0f, 230.0f, 340.0f + i * 70.0f, 400.0f, 255, 80, 160);
    }

    const u8 sizes[5] = {6, 12, 24, 48, 96};
    for (int i = 0; i < 5; i++) {
        GXSetPointSize(sizes[i], GX_TO_ZERO);
        point(50.0f + i * 110.0f, 440.0f, 160, 255, 80);
    }
}

GXT_TEST(primitives, line_point_sizes);
