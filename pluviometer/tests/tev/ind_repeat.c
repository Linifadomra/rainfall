#include <gxt/indirect.h>

static u8 second[256] __attribute__((aligned(32)));
static int built;

static void second_texel(int x, int y, u8 c[4]) {
    const int on = (x + y) & 1;
    c[0] = on ? 255 : 120;
    c[1] = on ? 255 : 200;
    c[2] = on ? 255 : 255;
    c[3] = 255;
}

static void draw(void) {
    if (!built) {
        gxt_build_rgba8(second, 8, 8, second_texel);
        gxt_flush(second, sizeof(second));
        built = 1;
    }
    gxt_ind_prepare();

    GXTexObj obj;
    GXInitTexObj(&obj, second, 8, 8, GX_TF_RGBA8, GX_REPEAT, GX_REPEAT, GX_FALSE);
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP2);

    GXSetNumTevStages(2);
    GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD0, GX_TEXMAP2, GX_COLOR_NULL);
    GXSetTevOp(GX_TEVSTAGE1, GX_MODULATE);

    gxt_ind_matrix(0.05f, 0.0f, 0.0f, 0.05f);
    GXSetTevIndWarp(GX_TEVSTAGE0, GX_INDTEXSTAGE0, GX_TRUE, GX_FALSE, GX_ITM_0);
    GXSetTevIndRepeat(GX_TEVSTAGE1);
    gxt_ind_quad(0, 1.0f);

    GXSetTevIndWarp(GX_TEVSTAGE0, GX_INDTEXSTAGE0, GX_TRUE, GX_FALSE, GX_ITM_0);
    GXSetTevDirect(GX_TEVSTAGE1);
    gxt_ind_quad(1, 1.0f);

    GXSetTevIndWarp(GX_TEVSTAGE0, GX_INDTEXSTAGE0, GX_TRUE, GX_FALSE, GX_ITM_0);
    GXSetTevIndRepeat(GX_TEVSTAGE1);
    gxt_ind_matrix(0.12f, 0.0f, 0.0f, 0.12f);
    gxt_ind_quad(2, 2.0f);

    GXSetNumTevStages(1);
}

GXT_TEST_NO_DISPLAY_LIST(tev, ind_repeat);
