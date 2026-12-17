#include <gxt/indirect.h>

static u8 offsets[64] __attribute__((aligned(32)));
static u8 palette[512] __attribute__((aligned(32)));
static int built;

static u16 palette_entry(int i, int salt) {
    const u32 v = (u32)(i * 2477 + salt * 6091 + (i * i) * 131 + 17);
    return (u16)(v ^ (v >> 7));
}

static void fill_palette(u8* out, int count, int salt) {
    for (int i = 0; i < count; i++) {
        const u16 v = palette_entry(i, salt);
        out[i * 2] = (u8)(v >> 8);
        out[i * 2 + 1] = (u8)v;
    }
}

static u8 offset_index(int x, int y) {
    return (u8)(x * 31 + y * 17 + 5);
}

static void use_ci_offsets(void) {
    if (!built) {
        gxt_build_8bit(offsets, 8, 8, offset_index);
        fill_palette(palette, 256, 5);
        gxt_flush(offsets, sizeof(offsets));
        gxt_flush(palette, sizeof(palette));
        built = 1;
    }
    GXTexObj obj;
    GXTlutObj tlut;
    GXInitTlutObj(&tlut, palette, GX_TL_RGB5A3, 256);
    GXLoadTlut(&tlut, GX_BIGTLUT0);
    GXInitTexObjCI(&obj, offsets, 8, 8, GX_TF_C8, GX_CLAMP, GX_CLAMP, GX_FALSE, GX_BIGTLUT0);
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP1);
}

static void draw(void) {
    gxt_ind_prepare();
    use_ci_offsets();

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

GXT_TEST_NO_DISPLAY_LIST(tev, ind_ci);
