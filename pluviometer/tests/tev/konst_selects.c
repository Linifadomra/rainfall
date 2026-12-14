#include <gxt/gxt.h>

static void draw(void) {
    GXColor k0 = {64, 128, 192, 255};
    GXColor k1 = {200, 40, 90, 255};
    GXColor k2 = {10, 250, 120, 255};
    GXColor k3 = {255, 200, 30, 255};
    GXSetTevKColor(GX_KCOLOR0, k0);
    GXSetTevKColor(GX_KCOLOR1, k1);
    GXSetTevKColor(GX_KCOLOR2, k2);
    GXSetTevKColor(GX_KCOLOR3, k3);

    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_KONST);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

    int selects[28];
    int n = 0;
    for (int i = 0; i < 8; i++)
        selects[n++] = i;
    for (int i = 12; i < 32; i++)
        selects[n++] = i;
    for (int i = 0; i < 28; i++) {
        GXSetTevKColorSel(GX_TEVSTAGE0, (GXTevKColorSel)selects[i]);
        const f32 x = 20.0f + (i % 7) * 86.0f;
        const f32 y = 20.0f + (i / 7) * 112.0f;
        gxt_rect(x, y, x + 76.0f, y + 100.0f, -0.5f, 255, 255, 255, 255);
    }
}

GXT_TEST(tev, konst_selects);
