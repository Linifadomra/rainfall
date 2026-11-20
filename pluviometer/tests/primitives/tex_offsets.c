#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 pixels[32] __attribute__((aligned(32)));
static int built;

static u16 texel(int x, int y) {
    return (u16)((x * 0x3800 + y * 0x0741 + 0x0842) & 0xFFFF);
}

static void shapes(f32 x, f32 y) {
    GXBegin(GX_POINTS, GX_VTXFMT0, 3);
    GXPosition3f32(x + 20.0f, y + 20.0f, -0.5f);
    GXTexCoord2f32(0.5f, 0.5f);
    GXPosition3f32(x + 80.0f, y + 20.0f, -0.5f);
    GXTexCoord2f32(0.25f, 0.75f);
    GXPosition3f32(x + 140.0f, y + 20.0f, -0.5f);
    GXTexCoord2f32(0.75f, 0.25f);
    GXEnd();
    GXBegin(GX_LINES, GX_VTXFMT0, 4);
    GXPosition3f32(x + 10.0f, y + 70.0f, -0.5f);
    GXTexCoord2f32(0.0f, 0.5f);
    GXPosition3f32(x + 150.0f, y + 70.0f, -0.5f);
    GXTexCoord2f32(1.0f, 0.5f);
    GXPosition3f32(x + 10.0f, y + 110.0f, -0.5f);
    GXTexCoord2f32(0.5f, 0.0f);
    GXPosition3f32(x + 150.0f, y + 130.0f, -0.5f);
    GXTexCoord2f32(0.5f, 1.0f);
    GXEnd();
}

static void draw(void) {
    if (!built) {
        gxt_build_16bit(pixels, 4, 4, texel);
        gxt_flush(pixels, sizeof(pixels));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();
    GXTexObj obj;
    GXInitTexObj(&obj, pixels, 4, 4, GX_TF_RGB565, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    GXSetPointSize(48, GX_TO_ZERO);
    GXSetLineWidth(40, GX_TO_ZERO);

    GXEnableTexOffsets(GX_TEXCOORD0, GX_FALSE, GX_FALSE);
    shapes(20.0f, 30.0f);

    GXEnableTexOffsets(GX_TEXCOORD0, GX_TRUE, GX_FALSE);
    shapes(220.0f, 30.0f);

    GXEnableTexOffsets(GX_TEXCOORD0, GX_FALSE, GX_TRUE);
    shapes(420.0f, 30.0f);

    GXEnableTexOffsets(GX_TEXCOORD0, GX_TRUE, GX_TRUE);
    shapes(20.0f, 250.0f);

    GXEnableTexOffsets(GX_TEXCOORD0, GX_FALSE, GX_FALSE);
}

GXT_TEST_NO_DISPLAY_LIST(primitives, tex_offsets);
