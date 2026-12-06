#include <gxt/gxt.h>

static void cell(int index, GXTevColorArg a, GXTevColorArg b, GXTevColorArg c, GXTevColorArg d, GXTevOp op, GXTevBias bias,
                 GXTevScale scale, GXBool clamp) {
    GXSetTevColorIn(GX_TEVSTAGE0, a, b, c, d);
    GXSetTevColorOp(GX_TEVSTAGE0, op, bias, scale, clamp, GX_TEVPREV);
    const f32 x = 20.0f + (index % 4) * 155.0f;
    const f32 y = 30.0f + (index / 4) * 150.0f;
    gxt_rect(x, y, x + 140.0f, y + 130.0f, -0.5f, 120, 60, 200, 255);
}

static void draw(void) {
    GXColorS10 negative = {-100, 300, 50, 255};
    GXColorS10 large = {200, -50, 500, 255};
    GXSetTevColorS10(GX_TEVREG0, negative);
    GXSetTevColorS10(GX_TEVREG1, large);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

    cell(0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE);
    cell(1, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE);
    cell(2, GX_CC_C0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE);
    cell(3, GX_CC_C0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C1, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE);
    cell(4, GX_CC_C0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_2, GX_TRUE);
    cell(5, GX_CC_C1, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC, GX_TEV_SUB, GX_TB_ADDHALF, GX_CS_SCALE_1, GX_TRUE);
    cell(6, GX_CC_C0, GX_CC_C1, GX_CC_HALF, GX_CC_ZERO, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE);
    cell(7, GX_CC_C0, GX_CC_C1, GX_CC_RASC, GX_CC_ZERO, GX_TEV_ADD, GX_TB_ZERO, GX_CS_DIVIDE_2, GX_FALSE);
}

GXT_TEST(tev, signed_registers);
