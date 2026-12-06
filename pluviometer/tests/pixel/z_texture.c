#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 z8[8 * 8] __attribute__((aligned(32)));
static u8 z16[8 * 8 * 2] __attribute__((aligned(32)));
static int built;

static u8 texel8(int x, int y) {
    (void)y;
    return (u8)(x * 36);
}

static u16 texel16(int x, int y) {
    (void)y;
    return (u16)(x * 9000);
}

static void cell(int index, GXZTexOp op, GXTexFmt fmt, u32 bias, void* data) {
    const f32 x = 20.0f + (index % 3) * 200.0f;
    const f32 y = 30.0f + (index / 3) * 210.0f;

    GXColor blue = {40, 90, 220, 255};
    GXColor red = {240, 40, 40, 255};
    GXSetZTexture(GX_ZT_DISABLE, GX_TF_Z8, 0);
    GXSetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
    GXSetTevColor(GX_TEVREG0, blue);
    gxt_tex_rect(x, y, x + 160.0f, y + 160.0f, -0.5f, 1.0f, 1.0f);
    GXSetTevColor(GX_TEVREG0, red);

    GXTexObj obj;
    GXInitTexObj(&obj, data, 8, 8, fmt, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);

    GXSetZTexture(op, fmt, bias);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    gxt_tex_rect(x, y, x + 160.0f, y + 160.0f, -0.5f, 1.0f, 1.0f);
}

static void draw(void) {
    if (!built) {
        gxt_build_8bit(z8, 8, 8, texel8);
        gxt_build_16bit(z16, 8, 8, texel16);
        gxt_flush(z8, sizeof(z8));
        gxt_flush(z16, sizeof(z16));
        built = 1;
    }
    gxt_vertex_format_texture();
    GXSetNumChans(0);
    GXSetNumTexGens(1);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXInvalidateTexAll();

    cell(0, GX_ZT_REPLACE, GX_TF_Z8, 0, z8);
    cell(1, GX_ZT_REPLACE, GX_TF_Z16, 0, z16);
    cell(2, GX_ZT_ADD, GX_TF_Z8, 0x20000, z8);
    cell(3, GX_ZT_ADD, GX_TF_Z16, 0x400000, z16);
    cell(4, GX_ZT_DISABLE, GX_TF_Z8, 0, z8);

    GXSetZTexture(GX_ZT_DISABLE, GX_TF_Z8, 0);
}

GXT_TEST_NO_DISPLAY_LIST(pixel, z_texture);
