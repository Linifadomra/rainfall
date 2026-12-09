#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 gradient[128] __attribute__((aligned(32)));
static u8 checker[256] __attribute__((aligned(32)));
static int built;

static u16 gradient_texel(int x, int y) {
    return (u16)((((x * 4) & 31) << 11) | (((y * 8) & 63) << 5) | 20);
}

static void checker_texel(int x, int y, u8 c[4]) {
    const int on = (x + y) & 1;
    c[0] = on ? 255 : 90;
    c[1] = on ? 220 : 120;
    c[2] = on ? 120 : 255;
    c[3] = on ? 255 : 64;
}

static void quad(f32 x, f32 y) {
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++) {
        const int right = (i == 1 || i == 2);
        const int low = (i >= 2);
        GXPosition3f32(x + (right ? 180.0f : 0.0f), y + (low ? 180.0f : 0.0f), -0.5f);
        GXColor4u8(230, 200, 160, 255);
        GXTexCoord2f32(right ? 1.0f : 0.0f, low ? 1.0f : 0.0f);
    }
    GXEnd();
}

static void second(GXTevColorArg a, GXTevColorArg b, GXTevColorArg c, GXTevColorArg d) {
    GXSetNumTevStages(2);
    GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD1, GX_TEXMAP1, GX_COLOR_NULL);
    GXSetTevColorIn(GX_TEVSTAGE1, a, b, c, d);
    GXSetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
    GXSetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
}

static void draw(void) {
    if (!built) {
        gxt_build_16bit(gradient, 8, 8, gradient_texel);
        gxt_build_rgba8(checker, 8, 8, checker_texel);
        gxt_flush(gradient, sizeof(gradient));
        gxt_flush(checker, sizeof(checker));
        built = 1;
    }
    gxt_vertex_format_color_texture();
    GXSetNumChans(1);
    GXSetNumTexGens(2);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    f32 twice[3][4] = {{2.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 2.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    GXLoadTexMtxImm(twice, GX_TEXMTX0, GX_MTX2x4);
    GXSetTexCoordGen(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX0, GX_TEXMTX0);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    GXInvalidateTexAll();

    GXTexObj a;
    GXTexObj b;
    GXInitTexObj(&a, gradient, 8, 8, GX_TF_RGB565, GX_REPEAT, GX_REPEAT, GX_FALSE);
    GXInitTexObjLOD(&a, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXInitTexObj(&b, checker, 8, 8, GX_TF_RGBA8, GX_REPEAT, GX_REPEAT, GX_FALSE);
    GXInitTexObjLOD(&b, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&a, GX_TEXMAP0);
    GXLoadTexObj(&b, GX_TEXMAP1);

    GXSetNumTevStages(1);
    quad(20.0f, 20.0f);

    second(GX_CC_ZERO, GX_CC_TEXC, GX_CC_CPREV, GX_CC_ZERO);
    quad(230.0f, 20.0f);

    second(GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV);
    quad(440.0f, 20.0f);

    second(GX_CC_CPREV, GX_CC_TEXC, GX_CC_TEXA, GX_CC_ZERO);
    quad(20.0f, 250.0f);

    second(GX_CC_ZERO, GX_CC_CPREV, GX_CC_TEXA, GX_CC_TEXC);
    quad(230.0f, 250.0f);

    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD1, GX_TEXMAP1, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    quad(440.0f, 250.0f);
}

GXT_TEST_NO_DISPLAY_LIST(texture, multi_texture);
