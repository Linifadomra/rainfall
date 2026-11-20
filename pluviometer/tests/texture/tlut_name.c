#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 c8[64] __attribute__((aligned(32)));
static u8 paletteA[256 * 2] __attribute__((aligned(32)));
static u8 paletteB[256 * 2] __attribute__((aligned(32)));
static int built;

static u8 index8(int x, int y) {
    return (u8)(x * 29 + y * 41 + 7);
}

static void fill(u8* out, int seed) {
    for (int i = 0; i < 256; i++) {
        u16 v = (u16)(((i * 0x1081 + seed) ^ (i << 3)) & 0xFFFF);
        out[i * 2] = (u8)(v >> 8);
        out[i * 2 + 1] = (u8)v;
    }
}

static void draw(void) {
    if (!built) {
        gxt_build_8bit(c8, 8, 8, index8);
        fill(paletteA, 0x0821);
        fill(paletteB, 0x4A52);
        gxt_flush(c8, sizeof(c8));
        gxt_flush(paletteA, sizeof(paletteA));
        gxt_flush(paletteB, sizeof(paletteB));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    GXTlutObj tlutA;
    GXTlutObj tlutB;
    GXInitTlutObj(&tlutA, paletteA, GX_TL_RGB565, 256);
    GXInitTlutObj(&tlutB, paletteB, GX_TL_RGB565, 256);
    GXLoadTlut(&tlutA, GX_BIGTLUT0);
    GXLoadTlut(&tlutB, GX_BIGTLUT1);

    GXTexObj obj;
    GXInitTexObjCI(&obj, c8, 8, 8, GX_TF_C8, GX_CLAMP, GX_CLAMP, GX_FALSE, GX_BIGTLUT0);
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    gxt_tex_rect(20.0f, 40.0f, 180.0f, 200.0f, -0.5f, 1.0f, 1.0f);

    GXInitTexObjTlut(&obj, GX_BIGTLUT1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    gxt_tex_rect(220.0f, 40.0f, 380.0f, 200.0f, -0.5f, 1.0f, 1.0f);

    GXInitTexObjTlut(&obj, GX_BIGTLUT0);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    gxt_tex_rect(420.0f, 40.0f, 580.0f, 200.0f, -0.5f, 1.0f, 1.0f);
}

GXT_TEST_NO_DISPLAY_LIST(texture, tlut_name);
