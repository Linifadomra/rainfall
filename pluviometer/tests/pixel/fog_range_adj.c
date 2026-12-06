#include <gxt/gxt.h>

static void draw(void) {
    gxt_use_perspective();
    f32 proj[4][4];
    gxt_perspective_matrix(proj);

    GXFogAdjTable table;
    GXInitFogAdjTable(&table, GXT_WIDTH, proj);

    GXColor fog = {0, 0, 255, 255};
    GXSetFog(GX_FOG_PERSP_LIN, 100.0f, 500.0f, 10.0f, 1000.0f, fog);

    GXSetFogRangeAdj(GX_FALSE, 0, &table);
    gxt_view_rect(20.0f, 20.0f, 620.0f, 140.0f, 280.0f, 255, 128, 0, 255);

    GXSetFogRangeAdj(GX_TRUE, 320, &table);
    gxt_view_rect(20.0f, 170.0f, 620.0f, 290.0f, 280.0f, 255, 128, 0, 255);

    GXSetFogRangeAdj(GX_TRUE, 100, &table);
    gxt_view_rect(20.0f, 320.0f, 620.0f, 440.0f, 280.0f, 255, 128, 0, 255);

    GXSetFogRangeAdj(GX_FALSE, 0, &table);
}

GXT_TEST(pixel, fog_range_adj);
