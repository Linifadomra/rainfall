#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 pixels[32] __attribute__((aligned(32)));
static int built;

static u16 texel(int x, int y) {
    return (u16)((x * 0x3800 + y * 0x0741 + 0x0842) & 0xFFFF);
}

static void quad(int index, f32 s0, f32 t0, f32 s1, f32 t1) {
    const f32 x = 20.0f + (index % 3) * 200.0f;
    const f32 y = 30.0f + (index / 3) * 210.0f;
    gxt_tex_rect_st(x, y, x + 160.0f, y + 160.0f, -0.5f, s0, t0, s1, t1);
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
    GXInitTexObj(&obj, pixels, 4, 4, GX_TF_RGB565, GX_REPEAT, GX_REPEAT, GX_FALSE);
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);

    quad(0, 0.0f, 0.0f, 1.0f, 1.0f);

    GXSetTexCoordScaleManually(GX_TEXCOORD0, GX_TRUE, 8, 8);
    quad(1, 0.0f, 0.0f, 1.0f, 1.0f);

    GXSetTexCoordScaleManually(GX_TEXCOORD0, GX_TRUE, 2, 2);
    quad(2, 0.0f, 0.0f, 1.0f, 1.0f);

    GXSetTexCoordScaleManually(GX_TEXCOORD0, GX_TRUE, 8, 8);
    GXSetTexCoordBias(GX_TEXCOORD0, GX_TRUE, GX_TRUE);
    quad(3, 0.0f, 0.0f, 1.0f, 1.0f);

    GXSetTexCoordScaleManually(GX_TEXCOORD0, GX_FALSE, 4, 4);
    GXSetTexCoordBias(GX_TEXCOORD0, GX_FALSE, GX_FALSE);
    GXSetTexCoordCylWrap(GX_TEXCOORD0, GX_TRUE, GX_FALSE);
    quad(4, 0.8f, 0.0f, 0.2f, 1.0f);

    GXSetTexCoordCylWrap(GX_TEXCOORD0, GX_FALSE, GX_TRUE);
    quad(5, 0.0f, 0.8f, 1.0f, 0.2f);
    GXSetTexCoordCylWrap(GX_TEXCOORD0, GX_FALSE, GX_FALSE);
}

GXT_TEST(texgen, coord_modes);
