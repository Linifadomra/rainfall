#include <gxt/gxt.h>

static u8 list[2048] __attribute__((aligned(32)));
static u32 size;
static int recorded;

static void record(void) {
    GXBeginDisplayList(list, sizeof(list));
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(0.0f, 0.0f, 0.0f);
    GXColor4u8(240, 80, 60, 255);
    GXPosition3f32(120.0f, 0.0f, 0.0f);
    GXColor4u8(80, 240, 60, 255);
    GXPosition3f32(120.0f, 120.0f, 0.0f);
    GXColor4u8(60, 80, 240, 255);
    GXPosition3f32(0.0f, 120.0f, 0.0f);
    GXColor4u8(240, 240, 60, 255);
    GXEnd();
    GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
    GXPosition3f32(20.0f, 20.0f, 0.1f);
    GXColor4u8(255, 255, 255, 255);
    GXPosition3f32(100.0f, 30.0f, 0.1f);
    GXColor4u8(255, 255, 255, 255);
    GXPosition3f32(40.0f, 100.0f, 0.1f);
    GXColor4u8(255, 255, 255, 255);
    GXEnd();
    size = GXEndDisplayList();
    gxt_flush(list, size);
}

static void draw(void) {
    if (!recorded) {
        record();
        recorded = 1;
    }
    for (int i = 0; i < 6; i++) {
        f32 m[3][4];
        gxt_identity(m);
        m[0][0] = (i == 4) ? 0.5f : 1.0f;
        m[1][1] = (i == 5) ? 1.5f : 1.0f;
        m[0][3] = 20.0f + (i % 3) * 200.0f;
        m[1][3] = 30.0f + (i / 3) * 200.0f;
        m[2][3] = -0.5f;
        GXLoadPosMtxImm(m, GX_PNMTX0);
        GXCallDisplayList(list, size);
    }
}

GXT_TEST_NO_DISPLAY_LIST(primitives, display_list_record);
