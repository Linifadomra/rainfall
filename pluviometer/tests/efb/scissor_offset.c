#include <gxt/gxt.h>

static void fill(u8 r, u8 g, u8 b) {
    gxt_rect(0.0f, 0.0f, 640.0f, 480.0f, -0.5f, r, g, b, 255);
}

static void draw(void) {
    GXSetScissorBoxOffset(0, 0);
    GXSetScissor(20, 20, 180, 120);
    fill(230, 60, 60);

    GXSetScissorBoxOffset(100, 0);
    GXSetScissor(120, 200, 160, 100);
    fill(60, 220, 90);

    GXSetScissorBoxOffset(0, 100);
    GXSetScissor(320, 20, 160, 100);
    fill(70, 90, 240);

    GXSetScissorBoxOffset(64, 64);
    GXSetScissor(400, 250, 200, 140);
    fill(240, 220, 60);

    GXSetScissorBoxOffset(0, 0);
    GXSetScissor(0, 0, GXT_WIDTH, GXT_HEIGHT);
}

GXT_TEST(efb, scissor_offset);
