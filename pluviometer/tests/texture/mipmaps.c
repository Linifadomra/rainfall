#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 pixels[128 + 32 + 32 + 32] __attribute__((aligned(32)));
static int built;

static u16 level0(int x, int y) {
    (void)x;
    (void)y;
    return GXT_MIP_COLOR(0);
}

static u16 level1(int x, int y) {
    (void)x;
    (void)y;
    return GXT_MIP_COLOR(1);
}

static u16 level2(int x, int y) {
    (void)x;
    (void)y;
    return GXT_MIP_COLOR(2);
}

static u16 level3(int x, int y) {
    (void)x;
    (void)y;
    return GXT_MIP_COLOR(3);
}

static void quad(f32 x, f32 y, f32 repeat, GXTexFilter minFilter) {
    GXTexObj obj;
    GXInitTexObj(&obj, pixels, 8, 8, GX_TF_RGB565, GX_REPEAT, GX_REPEAT, GX_TRUE);
    GXInitTexObjLOD(&obj, minFilter, GX_NEAR, 0.0f, 3.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    gxt_tex_rect(x, y, x + 64.0f, y + 64.0f, -0.5f, repeat, repeat);
}

static void draw(void) {
    if (!built) {
        gxt_build_16bit(pixels, 8, 8, level0);
        gxt_build_16bit(pixels + 128, 4, 4, level1);
        gxt_build_16bit(pixels + 160, 2, 2, level2);
        gxt_build_16bit(pixels + 192, 1, 1, level3);
        gxt_flush(pixels, sizeof(pixels));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    const f32 repeats[6] = {8.0f, 12.0f, 16.0f, 24.0f, 32.0f, 64.0f};
    for (int i = 0; i < 6; i++) {
        quad(20.0f + i * 100.0f, 40.0f, repeats[i], GX_NEAR_MIP_NEAR);
        quad(20.0f + i * 100.0f, 160.0f, repeats[i], GX_LIN_MIP_NEAR);
        quad(20.0f + i * 100.0f, 280.0f, repeats[i], GX_LIN_MIP_LIN);
    }
}

GXT_TEST(texture, mipmaps);
