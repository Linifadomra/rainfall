#include <gxt/gxt.h>

static void cell(int index, GXTevAlphaArg a, GXTevAlphaArg b, GXTevAlphaArg c, GXTevAlphaArg d, GXTevOp op, GXTevBias bias,
                 GXTevScale scale, GXBool clamp) {
    GXSetTevAlphaIn(GX_TEVSTAGE0, a, b, c, d);
    GXSetTevAlphaOp(GX_TEVSTAGE0, op, bias, scale, clamp, GX_TEVPREV);
    const f32 x = 20.0f + (index % 4) * 150.0f;
    const f32 y = 20.0f + (index / 4) * 150.0f;
    GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    gxt_rect(x, y, x + 130.0f, y + 130.0f, -0.5f, 220, 110, 40, 255);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    gxt_rect(x, y, x + 130.0f, y + 130.0f, -0.5f, 20, 60, 250, 180);
}

static void draw(void) {
    GXColor konst = {0, 0, 0, 100};
    GXSetTevKColor(GX_KCOLOR0, konst);
    GXSetTevKAlphaSel(GX_TEVSTAGE0, GX_TEV_KASEL_K0_A);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

    cell(0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE);
    cell(1, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE);
    cell(2, GX_CA_KONST, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE);
    cell(3, GX_CA_KONST, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE);
    cell(4, GX_CA_ZERO, GX_CA_KONST, GX_CA_RASA, GX_CA_ZERO, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE);
    cell(5, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_2, GX_TRUE);
    cell(6, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA, GX_TEV_ADD, GX_TB_ZERO, GX_CS_DIVIDE_2, GX_TRUE);
    cell(7, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA, GX_TEV_ADD, GX_TB_SUBHALF, GX_CS_SCALE_1, GX_TRUE);
    cell(8, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA, GX_TEV_ADD, GX_TB_ADDHALF, GX_CS_SCALE_1, GX_TRUE);
    cell(9, GX_CA_RASA, GX_CA_KONST, GX_CA_ZERO, GX_CA_ZERO, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE);
    cell(10, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA, GX_TEV_COMP_A8_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE);
    cell(11, GX_CA_RASA, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_TEV_COMP_A8_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE);
}

GXT_TEST(tev, alpha_chain);
