#include <gxt/gxt.h>
#include <gxt/tex.h>

#define I4_W 24
#define I4_H 16
#define I8_W 24
#define I8_H 12

static u8 i4[192] __attribute__((aligned(32)));
static u8 i8[288] __attribute__((aligned(32)));
static int built;

static u8 nibble(int x, int y) {
    return (u8)((x * 5 + y * 3 + (x >> 2) * 7) & 15);
}

static u8 byte(int x, int y) {
    return (u8)(x * 11 + y * 23 + ((x ^ y) & 3) * 40);
}

static void show(int index, void* data, int w, int h, GXTexFmt format, GXTexWrapMode wrap, GXTexFilter filter) {
    GXTexObj obj;
    GXInitTexObj(&obj, data, w, h, format, wrap, wrap, GX_FALSE);
    GXInitTexObjLOD(&obj, filter, filter, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    const f32 x = 20.0f + (index % 4) * 150.0f;
    const f32 y = 20.0f + (index / 4) * 150.0f;
    gxt_tex_rect(x, y, x + 140.0f, y + 140.0f, -0.5f, 2.0f, 2.0f);
}

static void draw(void) {
    if (!built) {
        gxt_build_4bit(i4, I4_W, I4_H, nibble);
        gxt_build_8bit(i8, I8_W, I8_H, byte);
        gxt_flush(i4, sizeof(i4));
        gxt_flush(i8, sizeof(i8));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    const GXTexWrapMode wraps[3] = {GX_CLAMP, GX_REPEAT, GX_MIRROR};
    const GXTexFilter filters[2] = {GX_NEAR, GX_LINEAR};
    int index = 0;
    for (int w = 0; w < 3; w++) {
        for (int f = 0; f < 2; f++) {
            show(index++, i4, I4_W, I4_H, GX_TF_I4, wraps[w], filters[f]);
        }
    }
    for (int w = 0; w < 3; w++) {
        for (int f = 0; f < 2; f++) {
            show(index++, i8, I8_W, I8_H, GX_TF_I8, wraps[w], filters[f]);
        }
    }
}

GXT_TEST_NO_DISPLAY_LIST(texture, intensity_filters);
