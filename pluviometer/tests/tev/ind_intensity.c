#include <gxt/indirect.h>

static u8 offsets_i8[64] __attribute__((aligned(32)));
static int built;

static u8 offset_byte(int x, int y) {
    return (u8)(x * 36 + y * 18);
}

static void use_intensity_offsets(void) {
    if (!built) {
        gxt_build_8bit(offsets_i8, 8, 8, offset_byte);
        gxt_flush(offsets_i8, sizeof(offsets_i8));
        built = 1;
    }
    GXTexObj obj;
    GXInitTexObj(&obj, offsets_i8, 8, 8, GX_TF_I8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP1);
}

static void draw(void) {
    gxt_ind_prepare();
    use_intensity_offsets();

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

GXT_TEST_NO_DISPLAY_LIST(tev, ind_intensity);
