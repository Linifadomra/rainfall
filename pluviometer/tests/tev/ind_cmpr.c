#include <gxt/indirect.h>

static u8 offsets_cmpr[32] __attribute__((aligned(32)));
static int built;

static void use_cmpr_offsets(void) {
    if (!built) {
        gxt_build_cmpr(offsets_cmpr, 8, 8, 31);
        gxt_flush(offsets_cmpr, sizeof(offsets_cmpr));
        built = 1;
    }
    GXTexObj obj;
    GXInitTexObj(&obj, offsets_cmpr, 8, 8, GX_TF_CMPR, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP1);
}

static void draw(void) {
    gxt_ind_prepare();
    use_cmpr_offsets();

    gxt_ind_matrix(0.05f, 0.0f, 0.0f, 0.05f);
    GXSetTevIndWarp(GX_TEVSTAGE0, GX_INDTEXSTAGE0, GX_FALSE, GX_FALSE, GX_ITM_0);
    gxt_ind_quad(0, 1.0f);

    GXSetTevIndWarp(GX_TEVSTAGE0, GX_INDTEXSTAGE0, GX_TRUE, GX_FALSE, GX_ITM_0);
    gxt_ind_quad(1, 1.0f);

    gxt_ind_matrix(0.0f, 0.08f, -0.08f, 0.0f);
    GXSetTevIndWarp(GX_TEVSTAGE0, GX_INDTEXSTAGE0, GX_TRUE, GX_FALSE, GX_ITM_0);
    gxt_ind_quad(2, 1.0f);

    gxt_ind_matrix(0.2f, 0.1f, 0.1f, 0.2f);
    GXSetTevIndWarp(GX_TEVSTAGE0, GX_INDTEXSTAGE0, GX_TRUE, GX_FALSE, GX_ITM_0);
    gxt_ind_quad(3, 2.0f);
}

GXT_TEST_NO_DISPLAY_LIST(tev, ind_cmpr);
