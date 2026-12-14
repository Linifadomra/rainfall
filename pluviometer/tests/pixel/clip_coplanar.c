#include <gxt/gxt.h>

static void draw(void) {
    gxt_use_perspective();

    GXSetClipMode(GX_CLIP_ENABLE);
    gxt_view_rect(-200.0f, 20.0f, 300.0f, 120.0f, 200.0f, 40, 200, 90, 255);
    gxt_view_rect(340.0f, 20.0f, 700.0f, 120.0f, 200.0f, 200, 90, 40, 255);

    GXSetClipMode(GX_CLIP_DISABLE);
    gxt_view_rect(20.0f, 140.0f, 300.0f, 240.0f, 200.0f, 40, 200, 90, 255);
    gxt_view_rect(340.0f, 140.0f, 620.0f, 240.0f, 200.0f, 200, 90, 40, 255);
    GXSetClipMode(GX_CLIP_ENABLE);

    f32 ortho[4][4];
    gxt_ortho(ortho);
    GXSetProjection(ortho, GX_ORTHOGRAPHIC);

    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    gxt_rect(60.0f, 270.0f, 220.0f, 430.0f, -0.5f, 220, 220, 60, 255);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
    gxt_rect(100.0f, 310.0f, 180.0f, 390.0f, -0.5f, 40, 60, 220, 255);

    GXSetCoPlanar(GX_TRUE);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    gxt_rect(300.0f, 270.0f, 460.0f, 430.0f, -0.5f, 220, 220, 60, 255);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
    gxt_rect(340.0f, 310.0f, 420.0f, 390.0f, -0.5f, 40, 60, 220, 255);
    GXSetCoPlanar(GX_FALSE);
}

GXT_TEST(pixel, clip_coplanar);
