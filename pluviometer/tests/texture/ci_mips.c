#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 pixels[416] __attribute__((aligned(32)));
static u8 palette8[512] __attribute__((aligned(32)));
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

#define LEVEL(n) \
    static u8 level##n(int x, int y) { return (u8)(x * 29 + y * 41 + (n) * 53 + 7); }

LEVEL(0)
LEVEL(1)
LEVEL(2)
LEVEL(3)
LEVEL(4)

static void quad(int column, int row, f32 repeat, GXTexFilter minFilter) {
    GXTexObj obj;
    GXInitTexObjCI(&obj, pixels, 16, 16, GX_TF_C8, GX_REPEAT, GX_REPEAT, GX_TRUE, GX_BIGTLUT0);
    GXInitTexObjLOD(&obj, minFilter, GX_NEAR, 0.0f, 4.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    const f32 x = 20.0f + column * 100.0f;
    const f32 y = 40.0f + row * 120.0f;
    gxt_tex_rect(x, y, x + 64.0f, y + 64.0f, -0.5f, repeat, repeat);
}

static void draw(void) {
    if (!built) {
        gxt_build_8bit(pixels, 16, 16, level0);
        gxt_build_8bit(pixels + 256, 8, 8, level1);
        gxt_build_8bit(pixels + 320, 4, 4, level2);
        gxt_build_8bit(pixels + 352, 2, 2, level3);
        gxt_build_8bit(pixels + 384, 1, 1, level4);
        fill_palette(palette8, 256, 4);
        gxt_flush(pixels, sizeof(pixels));
        gxt_flush(palette8, sizeof(palette8));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    GXTlutObj tlut;
    GXInitTlutObj(&tlut, palette8, GX_TL_RGB5A3, 256);
    GXLoadTlut(&tlut, GX_BIGTLUT0);

    const f32 repeats[6] = {2.0f, 3.0f, 4.0f, 8.0f, 12.0f, 16.0f};
    const GXTexFilter filters[3] = {GX_NEAR_MIP_NEAR, GX_LIN_MIP_NEAR, GX_LIN_MIP_LIN};
    for (int row = 0; row < 3; row++) {
        for (int i = 0; i < 6; i++) {
            quad(i, row, repeats[i], filters[row]);
        }
    }
}

GXT_TEST_NO_DISPLAY_LIST(texture, ci_mips);
