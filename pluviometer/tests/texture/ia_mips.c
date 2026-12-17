#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 ia4[416] __attribute__((aligned(32)));
static u8 ia8[736] __attribute__((aligned(32)));
static int built;

#define IA4_LEVEL(n) \
    static u8 ia4_level##n(int x, int y) { \
        return (u8)((((x * 7 + y * 3 + (n) * 5 + 2) & 15) << 4) | ((x * 3 + y * 5 + (n) * 4) & 15)); \
    }
#define IA8_LEVEL(n) \
    static u16 ia8_level##n(int x, int y) { \
        return (u16)((((x * 17 + y * 5 + (n) * 43 + 30) & 255) << 8) | ((x * 13 + y * 29 + (n) * 51) & 255)); \
    }

IA4_LEVEL(0)
IA4_LEVEL(1)
IA4_LEVEL(2)
IA4_LEVEL(3)
IA4_LEVEL(4)
IA8_LEVEL(0)
IA8_LEVEL(1)
IA8_LEVEL(2)
IA8_LEVEL(3)
IA8_LEVEL(4)

static void rect(f32 x0, f32 y0, f32 x1, f32 y1, f32 s, f32 t, u8 r, u8 g, u8 b) {
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++) {
        GXPosition3f32((i == 1 || i == 2) ? x1 : x0, (i >= 2) ? y1 : y0, -0.5f);
        GXColor4u8(r, g, b, 255);
        GXTexCoord2f32((i == 1 || i == 2) ? s : 0.0f, (i >= 2) ? t : 0.0f);
    }
    GXEnd();
}

static void quad(int column, int row, void* data, GXTexFmt format, f32 repeat, GXTexFilter minFilter) {
    const f32 x = 20.0f + column * 100.0f;
    const f32 y = 40.0f + row * 120.0f;

    GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    rect(x, y, x + 64.0f, y + 64.0f, 0.0f, 0.0f, 40, 120, 200);

    GXTexObj obj;
    GXInitTexObj(&obj, data, 16, 16, format, GX_REPEAT, GX_REPEAT, GX_TRUE);
    GXInitTexObjLOD(&obj, minFilter, GX_NEAR, 0.0f, 4.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    GXSetTevOp(GX_TEVSTAGE0, GX_REPLACE);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    rect(x, y, x + 64.0f, y + 64.0f, repeat, repeat, 255, 255, 255);
}

static void draw(void) {
    if (!built) {
        gxt_build_8bit(ia4, 16, 16, ia4_level0);
        gxt_build_8bit(ia4 + 256, 8, 8, ia4_level1);
        gxt_build_8bit(ia4 + 320, 4, 4, ia4_level2);
        gxt_build_8bit(ia4 + 352, 2, 2, ia4_level3);
        gxt_build_8bit(ia4 + 384, 1, 1, ia4_level4);
        gxt_build_16bit(ia8, 16, 16, ia8_level0);
        gxt_build_16bit(ia8 + 512, 8, 8, ia8_level1);
        gxt_build_16bit(ia8 + 640, 4, 4, ia8_level2);
        gxt_build_16bit(ia8 + 672, 2, 2, ia8_level3);
        gxt_build_16bit(ia8 + 704, 1, 1, ia8_level4);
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

    const f32 repeats[3] = {4.0f, 8.0f, 16.0f};
    const GXTexFilter filters[3] = {GX_NEAR_MIP_NEAR, GX_LIN_MIP_NEAR, GX_LIN_MIP_LIN};
    for (int row = 0; row < 3; row++) {
        for (int i = 0; i < 3; i++) {
            quad(i, row, ia4, GX_TF_IA4, repeats[i], filters[row]);
            quad(i + 3, row, ia8, GX_TF_IA8, repeats[i], filters[row]);
        }
    }
}

GXT_TEST_NO_DISPLAY_LIST(texture, ia_mips);
