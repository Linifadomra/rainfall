#include <gxt/gxt.h>

static void draw(void) {
    GXColor konst = {50, 80, 120, 255};
    GXSetTevKColor(GX_KCOLOR0, konst);
    GXSetTevKColorSel(GX_TEVSTAGE0, GX_TEV_KCSEL_K0);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_RASC, GX_CC_KONST, GX_CC_HALF, GX_CC_RASC);

    const GXTevOp ops[2] = {GX_TEV_ADD, GX_TEV_SUB};
    const GXTevBias biases[3] = {GX_TB_ZERO, GX_TB_ADDHALF, GX_TB_SUBHALF};
    const GXTevScale scales[4] = {GX_CS_SCALE_1, GX_CS_SCALE_2, GX_CS_SCALE_4, GX_CS_DIVIDE_2};
    int i = 0;
    for (int op = 0; op < 2; op++)
        for (int bias = 0; bias < 3; bias++)
            for (int scale = 0; scale < 4; scale++)
                for (int clamp = 0; clamp < 2; clamp++) {
                    GXSetTevColorOp(GX_TEVSTAGE0, ops[op], biases[bias], scales[scale], clamp ? GX_TRUE : GX_FALSE, GX_TEVPREV);
                    const f32 x = 16.0f + (i % 8) * 76.0f;
                    const f32 y = 16.0f + (i / 8) * 76.0f;
                    gxt_rect(x, y, x + 68.0f, y + 68.0f, -0.5f, 100, 150, 200, 255);
                    i++;
                }
}

GXT_TEST(tev, color_ops);
