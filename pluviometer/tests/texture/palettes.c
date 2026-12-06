#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 c4[32] __attribute__((aligned(32)));
static u8 c8[64] __attribute__((aligned(32)));
static u8 palette4[16 * 2] __attribute__((aligned(32)));
static u8 palette8[256 * 2] __attribute__((aligned(32)));
static int built;

static u8 index4(int x, int y) {
    return (u8)((x + y * 3) & 15);
}

static u8 index8(int x, int y) {
    return (u8)(x * 29 + y * 41 + 7);
}

static u16 entry(int i, int format) {
    if (format == 0) {
        return (u16)((i * 0x1081 + 0x0821) & 0xFFFF);
    }
    return (u16)(((i * 16 + 40) << 8) | (255 - i * 7));
}

static void fill_palette(u8* out, int count, int format) {
    for (int i = 0; i < count; i++) {
        u16 v = entry(i, format);
        out[i * 2] = (u8)(v >> 8);
        out[i * 2 + 1] = (u8)v;
    }
}

static void show(f32 x, f32 y, int is8, GXTlutFmt tlutFormat) {
    GXTlutObj tlut;
    GXTexObj obj;
    if (is8) {
        GXInitTlutObj(&tlut, palette8, tlutFormat, 256);
        GXLoadTlut(&tlut, GX_BIGTLUT0);
        GXInitTexObjCI(&obj, c8, 8, 8, GX_TF_C8, GX_CLAMP, GX_CLAMP, GX_FALSE, GX_BIGTLUT0);
    } else {
        GXInitTlutObj(&tlut, palette4, tlutFormat, 16);
        GXLoadTlut(&tlut, GX_TLUT0);
        GXInitTexObjCI(&obj, c4, 8, 8, GX_TF_C4, GX_CLAMP, GX_CLAMP, GX_FALSE, GX_TLUT0);
    }
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    gxt_tex_rect(x, y, x + 128.0f, y + 128.0f, -0.5f, 1.0f, 1.0f);
}

static void draw(void) {
    if (!built) {
        gxt_build_4bit(c4, 8, 8, index4);
        gxt_build_8bit(c8, 8, 8, index8);
        gxt_flush(c4, sizeof(c4));
        gxt_flush(c8, sizeof(c8));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    const GXTlutFmt formats[3] = {GX_TL_RGB565, GX_TL_RGB5A3, GX_TL_IA8};
    for (int i = 0; i < 3; i++) {
        fill_palette(palette4, 16, i == 2 ? 1 : 0);
        fill_palette(palette8, 256, i == 2 ? 1 : 0);
        gxt_flush(palette4, sizeof(palette4));
        gxt_flush(palette8, sizeof(palette8));
        show(20.0f + i * 200.0f, 20.0f, 0, formats[i]);
        show(20.0f + i * 200.0f, 200.0f, 1, formats[i]);
    }
}

GXT_TEST_NO_DISPLAY_LIST(texture, palettes);
