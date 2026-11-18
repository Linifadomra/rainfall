#include <gxt/gxt.h>

static void draw(void) {
    gxt_rect(20.0f, 20.0f, 620.0f, 460.0f, -0.5f, 40, 90, 160, 255);

    GXSetColorUpdate(GX_FALSE);
    gxt_rect(60.0f, 60.0f, 240.0f, 200.0f, -0.5f, 255, 0, 0, 255);

    GXSetColorUpdate(GX_TRUE);
    GXSetAlphaUpdate(GX_FALSE);
    gxt_rect(280.0f, 60.0f, 460.0f, 200.0f, -0.5f, 0, 255, 0, 255);

    GXSetAlphaUpdate(GX_TRUE);
    GXSetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
    GXSetColorUpdate(GX_FALSE);
    gxt_rect(60.0f, 260.0f, 240.0f, 420.0f, -0.9f, 255, 255, 0, 255);

    GXSetColorUpdate(GX_TRUE);
    GXSetZMode(GX_TRUE, GX_LESS, GX_TRUE);
    gxt_rect(120.0f, 300.0f, 300.0f, 440.0f, -0.5f, 255, 0, 255, 255);
}

GXT_TEST(pixel, write_masks);
