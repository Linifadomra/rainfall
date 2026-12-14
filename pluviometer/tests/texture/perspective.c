#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 pixels[128] __attribute__((aligned(32)));
static int built;

static u16 texel(int x, int y) {
    return ((x + y) & 1) ? 0xFFFF : 0x2104;
}

static void ground(f32 left, f32 right, f32 nearDepth, f32 farDepth, f32 yBottom, f32 yTop, int repeat) {
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(gxt_view_x(left, nearDepth), gxt_view_y(yBottom, nearDepth), -nearDepth);
    GXTexCoord2f32(0.0f, 0.0f);
    GXPosition3f32(gxt_view_x(right, nearDepth), gxt_view_y(yBottom, nearDepth), -nearDepth);
    GXTexCoord2f32((f32)repeat, 0.0f);
    GXPosition3f32(gxt_view_x(right, farDepth), gxt_view_y(yTop, farDepth), -farDepth);
    GXTexCoord2f32((f32)repeat, (f32)repeat);
    GXPosition3f32(gxt_view_x(left, farDepth), gxt_view_y(yTop, farDepth), -farDepth);
    GXTexCoord2f32(0.0f, (f32)repeat);
    GXEnd();
}

static void draw(void) {
    if (!built) {
        gxt_build_16bit(pixels, 8, 8, texel);
        gxt_flush(pixels, sizeof(pixels));
        built = 1;
    }
    gxt_texture_replace();
    gxt_use_perspective();
    GXInvalidateTexAll();

    GXTexObj obj;
    GXInitTexObj(&obj, pixels, 8, 8, GX_TF_RGB565, GX_REPEAT, GX_REPEAT, GX_FALSE);
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);

    ground(40.0f, 300.0f, 60.0f, 400.0f, 440.0f, 200.0f, 8);
    ground(340.0f, 600.0f, 400.0f, 60.0f, 200.0f, 440.0f, 8);
}

GXT_TEST(texture, perspective);
