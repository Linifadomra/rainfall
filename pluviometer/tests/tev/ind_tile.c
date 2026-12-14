#include <gxt/indirect.h>

static u8 atlas[32 * 32 * 4] __attribute__((aligned(32)));
static u8 map[4 * 4 * 4] __attribute__((aligned(32)));
static int built;

static void atlas_texel(int x, int y, u8 c[4]) {
    const int tile = (x / 16) + (y / 16) * 2;
    const int edge = ((x % 16) == 0 || (y % 16) == 0);
    c[0] = (u8)(edge ? 20 : 60 + tile * 60);
    c[1] = (u8)(edge ? 20 : 220 - tile * 55);
    c[2] = (u8)(edge ? 20 : 40 + (tile & 1) * 170);
    c[3] = 255;
}

static void map_texel(int x, int y, u8 c[4]) {
    c[0] = (u8)(((x + y) & 1) * 128);
    c[1] = (u8)((y & 1) * 128);
    c[2] = 0;
    c[3] = 255;
}

static void draw(void) {
    if (!built) {
        gxt_build_rgba8(atlas, 32, 32, atlas_texel);
        gxt_build_rgba8(map, 4, 4, map_texel);
        gxt_flush(atlas, sizeof(atlas));
        gxt_flush(map, sizeof(map));
        built = 1;
    }
    gxt_ind_prepare();

    GXTexObj atlasObj;
    GXTexObj mapObj;
    GXInitTexObj(&atlasObj, atlas, 32, 32, GX_TF_RGBA8, GX_REPEAT, GX_REPEAT, GX_FALSE);
    GXInitTexObjLOD(&atlasObj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXInitTexObj(&mapObj, map, 4, 4, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&mapObj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&atlasObj, GX_TEXMAP0);
    GXLoadTexObj(&mapObj, GX_TEXMAP1);

    GXSetTevIndTile(GX_TEVSTAGE0, GX_INDTEXSTAGE0, 16, 16, 16, 16, GX_ITF_8, GX_ITM_0, GX_ITB_NONE, GX_ITBA_OFF);
    gxt_ind_quad(0, 4.0f);

    GXSetTevIndTile(GX_TEVSTAGE0, GX_INDTEXSTAGE0, 16, 16, 32, 32, GX_ITF_8, GX_ITM_0, GX_ITB_NONE, GX_ITBA_OFF);
    gxt_ind_quad(1, 4.0f);

    GXSetTevIndTile(GX_TEVSTAGE0, GX_INDTEXSTAGE0, 32, 16, 32, 16, GX_ITF_8, GX_ITM_0, GX_ITB_NONE, GX_ITBA_OFF);
    gxt_ind_quad(2, 2.0f);

    GXSetTevIndTile(GX_TEVSTAGE0, GX_INDTEXSTAGE0, 16, 16, 16, 16, GX_ITF_5, GX_ITM_0, GX_ITB_ST, GX_ITBA_OFF);
    gxt_ind_quad(3, 4.0f);

    GXSetTevIndTile(GX_TEVSTAGE0, GX_INDTEXSTAGE0, 16, 32, 16, 32, GX_ITF_4, GX_ITM_0, GX_ITB_STU, GX_ITBA_OFF);
    gxt_ind_quad(4, 4.0f);

    GXSetTevIndTile(GX_TEVSTAGE0, GX_INDTEXSTAGE0, 16, 16, 16, 16, GX_ITF_8, GX_ITM_0, GX_ITB_NONE, GX_ITBA_S);
    gxt_ind_quad(5, 4.0f);
}

GXT_TEST_NO_DISPLAY_LIST(tev, ind_tile);
