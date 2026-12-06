#include <gxt/gxt.h>

static void alpha_passthrough(GXTevStageID stage) {
    GXSetTevAlphaIn(stage, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA);
    GXSetTevAlphaOp(stage, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
}

static void color(GXTevStageID stage, GXTevColorArg a, GXTevColorArg b, GXTevColorArg c, GXTevColorArg d, GXTevOp op,
                  GXTevBias bias, GXTevScale scale, GXBool clamp, GXTevRegID out) {
    GXSetTevColorIn(stage, a, b, c, d);
    GXSetTevColorOp(stage, op, bias, scale, clamp, out);
}

static void cell(int index) {
    const f32 x = 20.0f + (index % 3) * 200.0f;
    const f32 y = 20.0f + (index / 3) * 220.0f;
    gxt_rect(x, y, x + 160.0f, y + 180.0f, -0.5f, 180, 150, 200, 255);
}

static void draw(void) {
    GXColor k0 = {64, 128, 192, 255};
    GXColor k1 = {200, 40, 90, 255};
    GXColor reg0 = {30, 90, 150, 255};
    GXColor reg1 = {220, 180, 40, 255};
    GXSetTevKColor(GX_KCOLOR0, k0);
    GXSetTevKColor(GX_KCOLOR1, k1);
    GXSetTevColor(GX_TEVREG0, reg0);
    GXSetTevColor(GX_TEVREG1, reg1);

    GXSetNumTevStages(2);
    GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    alpha_passthrough(GX_TEVSTAGE0);
    alpha_passthrough(GX_TEVSTAGE1);

    color(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevKColorSel(GX_TEVSTAGE1, GX_TEV_KCSEL_K0);
    color(GX_TEVSTAGE1, GX_CC_ZERO, GX_CC_KONST, GX_CC_CPREV, GX_CC_ZERO, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    cell(0);

    GXSetNumTevStages(3);
    GXSetTevOrder(GX_TEVSTAGE2, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    alpha_passthrough(GX_TEVSTAGE2);
    color(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG2);
    GXSetTevKColorSel(GX_TEVSTAGE1, GX_TEV_KCSEL_K1);
    color(GX_TEVSTAGE1, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_KONST, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG1);
    color(GX_TEVSTAGE2, GX_CC_C2, GX_CC_C1, GX_CC_HALF, GX_CC_C0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    cell(1);

    GXSetNumTevStages(2);
    color(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_2, GX_FALSE, GX_TEVPREV);
    color(GX_TEVSTAGE1, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV, GX_TEV_ADD, GX_TB_ZERO, GX_CS_DIVIDE_2, GX_TRUE, GX_TEVPREV);
    cell(2);

    color(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_4, GX_TRUE, GX_TEVPREV);
    color(GX_TEVSTAGE1, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV, GX_TEV_ADD, GX_TB_ZERO, GX_CS_DIVIDE_2, GX_TRUE, GX_TEVPREV);
    cell(3);

    GXSetNumTevStages(1);
    const GXTevKColorSel fractions[2] = {GX_TEV_KCSEL_3_8, GX_TEV_KCSEL_7_8};
    for (int i = 0; i < 2; i++) {
        GXSetTevKColorSel(GX_TEVSTAGE0, fractions[i]);
        color(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_KONST, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        cell(4 + i);
    }
}

GXT_TEST(tev, stages);
