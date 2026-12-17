#include <gxt/gxt.h>
#include <gxt/tex.h>

#define IA4_W 24
#define IA4_H 16
#define IA8_W 24
#define IA8_H 12

static u8 ia4[384] __attribute__((aligned(32)));
static u8 ia8[576] __attribute__((aligned(32)));
static int built;

static u8 ia4_texel(int x, int y) {
    const u8 intensity = (u8)((x * 5 + y * 3 + (x >> 2) * 7) & 15);
    const u8 alpha = (u8)((x * 3 + y * 7 + ((x ^ y) & 1) * 5 + 4) & 15);
    return (u8)((alpha << 4) | intensity);
}

static u16 ia8_texel(int x, int y) {
    const u8 intensity = (u8)(x * 11 + y * 23 + ((x ^ y) & 3) * 40);
    const u8 alpha = (u8)(255 - ((x * 13 + y * 29) & 255));
    return (u16)((alpha << 8) | intensity);
}

static void rect(f32 x0, f32 y0, f32 x1, f32 y1, f32 s, f32 t, u8 r, u8 g, u8 b) {
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++) {
        GXPosition3f32((i == 1 || i == 2) ? x1 : x0, (i >= 2) ? y1 : y0, -0.5f);
        GXColor4u8(r, g, b, 255);
        GXTexCoord2f32((i == 1 || i == 2) ? s : 0.0f, (i >= 2) ? t : 0.0f);
    }
    GXEnd();
}

static void show(int index, void* data, int w, int h, GXTexFmt format, GXTexWrapMode wrap, GXTexFilter filter) {
    const f32 x = 20.0f + (index % 4) * 150.0f;
    const f32 y = 20.0f + (index / 4) * 150.0f;

    GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    rect(x, y, x + 140.0f, y + 140.0f, 0.0f, 0.0f, 200, 40, 60);

    GXTexObj obj;
    GXInitTexObj(&obj, data, w, h, format, wrap, wrap, GX_FALSE);
    GXInitTexObjLOD(&obj, filter, filter, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    GXSetTevOp(GX_TEVSTAGE0, GX_REPLACE);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    rect(x, y, x + 140.0f, y + 140.0f, 2.0f, 2.0f, 255, 255, 255);
}

static void draw(void) {
    if (!built) {
        gxt_build_8bit(ia4, IA4_W, IA4_H, ia4_texel);
        gxt_build_16bit(ia8, IA8_W, IA8_H, ia8_texel);
        gxt_flush(ia4, sizeof(ia4));
        gxt_flush(ia8, sizeof(ia8));
        built = 1;
    }
    gxt_vertex_format_color_texture();
    GXSetNumChans(1);
    GXSetNumTexGens(1);
    GXSetNumTevStages(1);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GXInvalidateTexAll();

    const GXTexWrapMode wraps[3] = {GX_CLAMP, GX_REPEAT, GX_MIRROR};
    const GXTexFilter filters[2] = {GX_NEAR, GX_LINEAR};
    int index = 0;
    for (int w = 0; w < 3; w++) {
        for (int f = 0; f < 2; f++) {
            show(index++, ia4, IA4_W, IA4_H, GX_TF_IA4, wraps[w], filters[f]);
        }
    }
    for (int w = 0; w < 3; w++) {
        for (int f = 0; f < 2; f++) {
            show(index++, ia8, IA8_W, IA8_H, GX_TF_IA8, wraps[w], filters[f]);
        }
    }
}

GXT_TEST_NO_DISPLAY_LIST(texture, ia_filters);
