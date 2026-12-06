#include <gxt/gxt.h>

static u8 positions[16 * 6] __attribute__((aligned(32)));
static u8 colors[8 * 4] __attribute__((aligned(32)));
static int built;

static void put16(u8* p, int v) {
    p[0] = (u8)(v >> 8);
    p[1] = (u8)v;
}

static void build(void) {
    for (int i = 0; i < 16; i++) {
        put16(positions + i * 6, 20 + (i % 4) * 150);
        put16(positions + i * 6 + 2, 30 + (i / 4) * 110);
        put16(positions + i * 6 + 4, 0);
    }
    for (int i = 0; i < 8; i++) {
        colors[i * 4] = (u8)(40 + i * 30);
        colors[i * 4 + 1] = (u8)(250 - i * 30);
        colors[i * 4 + 2] = (u8)(60 + (i & 1) * 150);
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
    GXSetVtxDesc(GX_VA_POS, GX_INDEX8);
    GXSetVtxDesc(GX_VA_CLR0, GX_INDEX8);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetArray(GX_VA_POS, positions, 6);
    GXSetArray(GX_VA_CLR0, colors, 4);
    GXInvalidateVtxCache();

    for (int row = 0; row < 3; row++) {
        for (int col = 0; col < 3; col++) {
            const int i = row * 4 + col;
            const int quad[4] = {i, i + 1, i + 5, i + 4};
            GXBegin(GX_QUADS, GX_VTXFMT0, 4);
            for (int v = 0; v < 4; v++) {
                GXPosition1x8((u8)quad[v]);
                GXColor1x8((u8)((row * 3 + col + v) & 7));
            }
            GXEnd();
        }
    }

    GXSetVtxDesc(GX_VA_POS, GX_INDEX16);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT1, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
    GXSetVtxAttrFmt(GX_VTXFMT1, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXBegin(GX_TRIANGLES, GX_VTXFMT1, 3);
    GXPosition1x16(0);
    GXColor4u8(255, 255, 255, 255);
    GXPosition1x16(3);
    GXColor4u8(255, 255, 255, 255);
    GXPosition1x16(15);
    GXColor4u8(255, 255, 255, 255);
    GXEnd();
}

GXT_TEST_NO_DISPLAY_LIST(primitives, indexed);
