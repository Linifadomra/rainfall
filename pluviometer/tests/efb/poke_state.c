#include <gxt/gxt.h>

static void draw(void) {
    GXPokeAlphaMode(GX_NEVER, 255);
    GXPokeAlphaRead(GX_READ_00);
    GXPokeAlphaUpdate(GX_FALSE);
    GXPokeBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXPokeColorUpdate(GX_FALSE);
    GXPokeDstAlpha(GX_TRUE, 0x40);
    GXPokeDither(GX_TRUE);
    GXPokeZMode(GX_FALSE, GX_NEVER, GX_FALSE);

    gxt_rect(40.0f, 40.0f, 300.0f, 200.0f, -0.5f, 220, 60, 60, 255);
    gxt_rect(180.0f, 120.0f, 420.0f, 320.0f, -0.4f, 60, 200, 80, 128);
    gxt_rect(320.0f, 60.0f, 600.0f, 400.0f, -0.3f, 60, 80, 230, 255);

    GXPokeAlphaMode(GX_ALWAYS, 0);
    GXPokeAlphaRead(GX_READ_FF);
    GXPokeAlphaUpdate(GX_TRUE);
    GXPokeBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    GXPokeColorUpdate(GX_TRUE);
    GXPokeDstAlpha(GX_FALSE, 0);
    GXPokeDither(GX_FALSE);
    GXPokeZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
}

GXT_TEST_NO_DISPLAY_LIST(efb, poke_state);
