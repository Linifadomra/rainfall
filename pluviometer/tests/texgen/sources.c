#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 pixels[128] __attribute__((aligned(32)));
static int built;

static u16 texel(int x, int y) {
    static const u16 colors[8] = {0xF800, 0x07E0, 0x001F, 0xFFE0, 0xF81F, 0x07FF, 0xFFFF, 0x8410};
    return colors[(x * 3 + y) & 7];
}

static void quad(f32 x, f32 y) {
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++) {
        const int right = (i == 1 || i == 2);
        const int low = (i >= 2);
        GXPosition3f32(x + (right ? 180.0f : 0.0f), y + (low ? 180.0f : 0.0f), -0.5f);
        GXNormal3f32(right ? 0.50252f : -0.50252f, low ? 0.50252f : -0.50252f, 0.70352f);
        GXTexCoord2f32(right ? 1.0f : 0.0f, low ? 1.0f : 0.0f);
        GXTexCoord2f32(right ? 4.0f : 0.0f, low ? 4.0f : 0.0f);
    }
    GXEnd();
}

static void draw(void) {
    if (!built) {
        gxt_build_16bit(pixels, 8, 8, texel);
        gxt_flush(pixels, sizeof(pixels));
        built = 1;
    }
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_NRM, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX1, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_NRM, GX_NRM_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX1, GX_TEX_ST, GX_F32, 0);
    f32 id[3][4];
    gxt_identity(id);
    GXLoadNrmMtxImm(id, GX_PNMTX0);
    GXSetNumChans(0);
    GXSetNumTexGens(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevOp(GX_TEVSTAGE0, GX_REPLACE);
    GXInvalidateTexAll();

    GXTexObj obj;
    GXInitTexObj(&obj, pixels, 8, 8, GX_TF_RGB565, GX_REPEAT, GX_REPEAT, GX_FALSE);
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);

    f32 half[3][4] = {{0.5f, 0.0f, 0.0f, 0.5f}, {0.0f, 0.5f, 0.0f, 0.5f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    GXLoadTexMtxImm(half, GX_TEXMTX0, GX_MTX3x4);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX3x4, GX_TG_NRM, GX_TEXMTX0);
    quad(20.0f, 20.0f);

    f32 wide[3][4] = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    GXLoadTexMtxImm(wide, GX_TEXMTX1, GX_MTX3x4);
    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX3x4, GX_TG_NRM, GX_TEXMTX1, GX_TRUE, GX_PTTEXMTX0);
    f32 post[3][4] = {{1.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    GXLoadTexMtxImm(post, GX_PTTEXMTX0, GX_MTX3x4);
    quad(230.0f, 20.0f);

    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX1, GX_IDENTITY);
    quad(440.0f, 20.0f);

    f32 scale[3][4] = {{1.0f / 90.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f / 90.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    GXLoadTexMtxImm(scale, GX_TEXMTX2, GX_MTX3x4);
    f32 postScale[3][4] = {{2.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 2.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    GXLoadTexMtxImm(postScale, GX_PTTEXMTX1, GX_MTX3x4);
    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX3x4, GX_TG_POS, GX_TEXMTX2, GX_FALSE, GX_PTTEXMTX1);
    quad(20.0f, 250.0f);

    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX3x4, GX_TG_POS, GX_TEXMTX2, GX_TRUE, GX_PTTEXMTX1);
    quad(230.0f, 250.0f);

    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX3x4, GX_TG_NRM, GX_TEXMTX0, GX_FALSE, GX_PTIDENTITY);
    quad(440.0f, 250.0f);
}

GXT_TEST_NO_DISPLAY_LIST(texgen, sources);
