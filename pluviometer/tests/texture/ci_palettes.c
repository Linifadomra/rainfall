#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 c8_data[64] __attribute__((aligned(32)));
static u8 c4_data[32] __attribute__((aligned(32)));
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
    return (u8)(x * 31 + y * 17 + 5);
}

static u8 index4(int x, int y) {
    return (u8)((x + y * 3) & 15);
}

static void draw(void) {
    if (!built) {
        gxt_build_8bit(c8_data, 8, 8, index8);
        gxt_build_4bit(c4_data, 8, 8, index4);
        gxt_flush(c8_data, sizeof(c8_data));
        gxt_flush(c4_data, sizeof(c4_data));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    const GXTlutFmt formats[4] = {GX_TL_RGB565, GX_TL_RGB5A3, GX_TL_IA8, GX_TL_RGB5A3};
    for (int i = 0; i < 4; i++) {
        fill_palette(palette8, 256, i + 1);
        fill_palette(palette4, 16, i + 11);
        gxt_flush(palette8, sizeof(palette8));
        gxt_flush(palette4, sizeof(palette4));

        GXTlutObj tlut8;
        GXTlutObj tlut4;
        GXInitTlutObj(&tlut8, palette8, formats[i], 256);
        GXLoadTlut(&tlut8, GX_BIGTLUT0);
        GXInitTlutObj(&tlut4, palette4, formats[i], 16);
        GXLoadTlut(&tlut4, GX_TLUT0);

        GXTexObj obj8;
        GXTexObj obj4;
        GXInitTexObjCI(&obj8, c8_data, 8, 8, GX_TF_C8, GX_CLAMP, GX_CLAMP, GX_FALSE, GX_BIGTLUT0);
        GXInitTexObjLOD(&obj8, GX_LINEAR, GX_LINEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
        GXLoadTexObj(&obj8, GX_TEXMAP0);
        gxt_tex_rect(20.0f + i * 150.0f, 40.0f, 160.0f + i * 150.0f, 180.0f, -0.5f, 1.0f, 1.0f);

        GXInitTexObjCI(&obj4, c4_data, 8, 8, GX_TF_C4, GX_CLAMP, GX_CLAMP, GX_FALSE, GX_TLUT0);
        GXInitTexObjLOD(&obj4, GX_LINEAR, GX_LINEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
        GXLoadTexObj(&obj4, GX_TEXMAP0);
        gxt_tex_rect(20.0f + i * 150.0f, 220.0f, 160.0f + i * 150.0f, 360.0f, -0.5f, 1.0f, 1.0f);
    }
}

GXT_TEST_NO_DISPLAY_LIST(texture, ci_palettes);
