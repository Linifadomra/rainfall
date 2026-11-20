#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 pixels[32] __attribute__((aligned(32)));
static int built;

static u16 texel(int x, int y) {
    return (u16)((x * 0x3800 + y * 0x0741 + 0x0842) & 0xFFFF);
}

static void quad(f32 x, f32 y, GXTexWrapMode wrap, GXTexFilter filter) {
    GXTexObj obj;
    GXInitTexObj(&obj, pixels, 4, 4, GX_TF_RGB565, wrap, wrap, GX_FALSE);
    GXInitTexObjLOD(&obj, filter, filter, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    gxt_tex_rect_st(x, y, x + 120.0f, y + 120.0f, -0.5f, -0.5f, -0.5f, 1.5f, 1.5f);
}

static void draw(void) {
    if (!built) {
        gxt_build_16bit(pixels, 4, 4, texel);
        gxt_flush(pixels, sizeof(pixels));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    const GXTexWrapMode wraps[3] = {GX_CLAMP, GX_REPEAT, GX_MIRROR};
    for (int i = 0; i < 3; i++) {
        quad(20.0f + i * 150.0f, 20.0f, wraps[i], GX_NEAR);
        quad(20.0f + i * 150.0f, 170.0f, wraps[i], GX_LINEAR);
    }
}

GXT_TEST(texture, wrap_filter);
