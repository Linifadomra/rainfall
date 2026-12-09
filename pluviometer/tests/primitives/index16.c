#include <gxt/gxt.h>

static u8 positions[8 * 8] __attribute__((aligned(32)));
static u8 colors[6 * 4] __attribute__((aligned(32)));
static int built;

static void put16(u8* p, int v) {
    p[0] = (u8)(v >> 8);
    p[1] = (u8)v;
}

static void build(void) {
    for (int i = 0; i < 8; i++) {
        put16(positions + i * 8, 40 + (i % 4) * 150);
        put16(positions + i * 8 + 2, 60 + (i / 4) * 200);
        put16(positions + i * 8 + 4, 0);
        put16(positions + i * 8 + 6, 0);
    }
    for (int i = 0; i < 6; i++) {
        colors[i * 4] = (u8)(250 - i * 40);
        colors[i * 4 + 1] = (u8)(40 + i * 40);
        colors[i * 4 + 2] = (u8)(80 + (i & 1) * 130);
        colors[i * 4 + 3] = 255;
    }
    gxt_flush(positions, sizeof(positions));
    gxt_flush(colors, sizeof(colors));
}

static void draw(void) {
    if (!built) {
        build();
        built = 1;
    }
    f32 m[3][4];
    gxt_identity(m);
    m[2][3] = -0.5f;
    GXLoadPosMtxImm(m, GX_PNMTX0);

    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_INDEX16);
    GXSetVtxDesc(GX_VA_CLR0, GX_INDEX16);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetArray(GX_VA_POS, positions, 8);
    GXSetArray(GX_VA_CLR0, colors, 4);
    GXInvalidateVtxCache();

    const int quads[3][4] = {{0, 1, 5, 4}, {1, 2, 6, 5}, {2, 3, 7, 6}};
    for (int q = 0; q < 3; q++) {
        GXBegin(GX_QUADS, GX_VTXFMT0, 4);
        for (int v = 0; v < 4; v++) {
            GXPosition1x16((u16)quads[q][v]);
            GXColor1x16((u16)((q * 2 + v) % 6));
        }
        GXEnd();
    }
}

GXT_TEST_NO_DISPLAY_LIST(primitives, index16);
