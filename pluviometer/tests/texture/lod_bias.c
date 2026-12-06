#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 pixels[128 + 32 + 32 + 32] __attribute__((aligned(32)));
static int built;

static u16 red(int x, int y) {
    (void)x;
    (void)y;
    return GXT_MIP_COLOR(0);
}

static u16 green(int x, int y) {
    (void)x;
    (void)y;
    return GXT_MIP_COLOR(1);
}

static u16 blue(int x, int y) {
    (void)x;
    (void)y;
    return GXT_MIP_COLOR(2);
}

static u16 white(int x, int y) {
    (void)x;
    (void)y;
    return GXT_MIP_COLOR(3);
}

static void cell(int index, GXTexFilter filter, f32 minLod, f32 maxLod, f32 bias) {
    GXTexObj obj;
    GXInitTexObj(&obj, pixels, 8, 8, GX_TF_RGB565, GX_REPEAT, GX_REPEAT, GX_TRUE);
    GXInitTexObjLOD(&obj, filter, GX_NEAR, minLod, maxLod, bias, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    const f32 x = 20.0f + (index % 4) * 150.0f;
    const f32 y = 30.0f + (index / 4) * 150.0f;
    gxt_tex_rect(x, y, x + 120.0f, y + 120.0f, -0.5f, 15.0f, 15.0f);
}

static void draw(void) {
    if (!built) {
        gxt_build_16bit(pixels, 8, 8, red);
        gxt_build_16bit(pixels + 128, 4, 4, green);
        gxt_build_16bit(pixels + 160, 2, 2, blue);
        gxt_build_16bit(pixels + 192, 1, 1, white);
        gxt_flush(pixels, sizeof(pixels));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    cell(0, GX_NEAR_MIP_NEAR, 0.0f, 3.0f, 0.0f);
    cell(1, GX_NEAR_MIP_NEAR, 0.0f, 3.0f, 1.0f);
    cell(2, GX_NEAR_MIP_NEAR, 0.0f, 3.0f, 2.0f);
    cell(3, GX_NEAR_MIP_NEAR, 0.0f, 3.0f, 3.0f);
    cell(4, GX_NEAR_MIP_NEAR, 0.0f, 3.0f, -1.5f);
    cell(5, GX_NEAR_MIP_NEAR, 1.0f, 3.0f, 0.0f);
    cell(6, GX_NEAR_MIP_NEAR, 0.0f, 1.0f, 3.0f);
    cell(7, GX_LIN_MIP_LIN, 0.0f, 3.0f, 0.5f);
}

GXT_TEST_NO_DISPLAY_LIST(texture, lod_bias);
