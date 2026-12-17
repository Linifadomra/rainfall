#include <gxt/gxt.h>
#include <gxt/tex.h>

#define A_W 24
#define A_H 16
#define B_W 20
#define B_H 12

static u8 tex_a[768] __attribute__((aligned(32)));
static u8 tex_b[480] __attribute__((aligned(32)));
static int built;

static u16 texel_a(int x, int y) {
    return (u16)((x * 2477 + y * 6091 + x * y * 131 + (x >> 2) * 4001) & 0xFFFF);
}

static u16 texel_b(int x, int y) {
    return (u16)((x * 3011 + y * 1873 + ((x ^ y) & 7) * 5077 + 911) & 0xFFFF);
}

static void show(int index, void* data, int w, int h, GXTexWrapMode wrap, GXTexFilter filter) {
    GXTexObj obj;
    GXInitTexObj(&obj, data, w, h, GX_TF_RGB565, wrap, wrap, GX_FALSE);
    GXInitTexObjLOD(&obj, filter, filter, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    const f32 x = 20.0f + (index % 4) * 150.0f;
    const f32 y = 20.0f + (index / 4) * 150.0f;
    gxt_tex_rect(x, y, x + 140.0f, y + 140.0f, -0.5f, 2.0f, 2.0f);
}

static void draw(void) {
    if (!built) {
        gxt_build_16bit(tex_a, A_W, A_H, texel_a);
        gxt_build_16bit(tex_b, B_W, B_H, texel_b);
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

GXT_TEST_NO_DISPLAY_LIST(texture, rgb565_filters);
