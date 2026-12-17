#include <gxt/gxt.h>
#include <gxt/tex.h>

#define A_W 24
#define A_H 16
#define B_W 20
#define B_H 12

static u8 c8_data[192] __attribute__((aligned(32)));
static u8 c4_data[192] __attribute__((aligned(32)));
static u8 palette8[512] __attribute__((aligned(32)));
static u8 palette4[32] __attribute__((aligned(32)));
static int built;

static u16 palette_entry(int i, int salt) {
    const u32 v = (u32)(i * 2477 + salt * 6091 + (i * i) * 131 + 17);
    return (u16)(v ^ (v >> 7));
}

static void fill_palette(u8* out, int count, int salt) {
    for (int i = 0; i < count; i++) {
        const u16 v = palette_entry(i, salt);
        out[i * 2] = (u8)(v >> 8);
        out[i * 2 + 1] = (u8)v;
    }
}

static u8 index8(int x, int y) {
    return (u8)(x * 29 + y * 41 + (x ^ y) * 7 + 3);
}

static u8 index4(int x, int y) {
    return (u8)((x * 3 + y * 5 + (x >> 2)) & 15);
}

static void show(int index, int is8, GXTexWrapMode wrap, GXTexFilter filter) {
    GXTexObj obj;
    if (is8) {
        GXInitTexObjCI(&obj, c8_data, A_W, A_H, GX_TF_C8, wrap, wrap, GX_FALSE, GX_BIGTLUT0);
    } else {
        GXInitTexObjCI(&obj, c4_data, B_W, B_H, GX_TF_C4, wrap, wrap, GX_FALSE, GX_TLUT0);
    }
    GXInitTexObjLOD(&obj, filter, filter, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    const f32 x = 20.0f + (index % 4) * 150.0f;
    const f32 y = 20.0f + (index / 4) * 150.0f;
    gxt_tex_rect(x, y, x + 140.0f, y + 140.0f, -0.5f, 2.0f, 2.0f);
}

static void draw(void) {
    if (!built) {
        gxt_build_8bit(c8_data, A_W, A_H, index8);
        gxt_build_4bit(c4_data, B_W, B_H, index4);
        fill_palette(palette8, 256, 1);
        fill_palette(palette4, 16, 2);
        gxt_flush(c8_data, sizeof(c8_data));
        gxt_flush(c4_data, sizeof(c4_data));
        gxt_flush(palette8, sizeof(palette8));
        gxt_flush(palette4, sizeof(palette4));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    GXTlutObj tlut8;
    GXTlutObj tlut4;
    GXInitTlutObj(&tlut8, palette8, GX_TL_RGB5A3, 256);
    GXLoadTlut(&tlut8, GX_BIGTLUT0);
    GXInitTlutObj(&tlut4, palette4, GX_TL_RGB5A3, 16);
    GXLoadTlut(&tlut4, GX_TLUT0);

    const GXTexWrapMode wraps[3] = {GX_CLAMP, GX_REPEAT, GX_MIRROR};
    const GXTexFilter filters[2] = {GX_NEAR, GX_LINEAR};
    int index = 0;
    for (int is8 = 1; is8 >= 0; is8--) {
        for (int w = 0; w < 3; w++) {
            for (int f = 0; f < 2; f++) {
                show(index++, is8, wraps[w], filters[f]);
            }
        }
    }
}

GXT_TEST_NO_DISPLAY_LIST(texture, ci_filters);
