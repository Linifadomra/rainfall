#include <gxt/gxt.h>
#include <gxt/tex.h>

#define A_W 24
#define A_H 16
#define B_W 20
#define B_H 12

static u8 tex_a[192] __attribute__((aligned(32)));
static u8 tex_b[192] __attribute__((aligned(32)));
static int built;

static void show(int index, void* data, int w, int h, GXTexWrapMode wrap, GXTexFilter filter) {
    GXTexObj obj;
    GXInitTexObj(&obj, data, w, h, GX_TF_CMPR, wrap, wrap, GX_FALSE);
    GXInitTexObjLOD(&obj, filter, filter, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    const f32 x = 20.0f + (index % 4) * 150.0f;
    const f32 y = 20.0f + (index / 4) * 150.0f;
    gxt_tex_rect(x, y, x + 140.0f, y + 140.0f, -0.5f, 2.0f, 2.0f);
}

static void draw(void) {
    if (!built) {
        gxt_build_cmpr(tex_a, A_W, A_H, 7);
        gxt_build_cmpr(tex_b, B_W, B_H, 19);
        gxt_flush(tex_a, sizeof(tex_a));
        gxt_flush(tex_b, sizeof(tex_b));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    const GXTexWrapMode wraps[3] = {GX_CLAMP, GX_REPEAT, GX_MIRROR};
    const GXTexFilter filters[2] = {GX_NEAR, GX_LINEAR};
    int index = 0;
    for (int w = 0; w < 3; w++) {
        for (int f = 0; f < 2; f++) {
            show(index++, tex_a, A_W, A_H, wraps[w], filters[f]);
        }
    }
    for (int w = 0; w < 3; w++) {
        for (int f = 0; f < 2; f++) {
            show(index++, tex_b, B_W, B_H, wraps[w], filters[f]);
        }
    }
}

GXT_TEST_NO_DISPLAY_LIST(texture, cmpr_filters);
