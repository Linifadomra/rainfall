#include <gxt/gxt.h>

static void corner(int kind, int x, int y) {
    switch (kind) {
    case 0: GXPosition2f32((f32)x, (f32)y); break;
    case 1: GXPosition2s16((s16)(x * 16), (s16)(y * 16)); break;
    case 2: GXPosition2u16((u16)(x * 4), (u16)(y * 4)); break;
    case 3: GXPosition2s8((s8)x, (s8)y); break;
    case 4: GXPosition2u8((u8)x, (u8)y); break;
    case 5: GXPosition2s16((s16)x, (s16)y); break;
    default: GXPosition2u8((u8)(x * 2), (u8)(y * 2)); break;
    }
}

static void cell(int index, int kind) {
    f32 m[3][4];
    gxt_identity(m);
    m[0][3] = 20.0f + (index % 4) * 150.0f;
    m[1][3] = 40.0f + (index / 4) * 200.0f;
    m[2][3] = -0.5f;
    GXLoadPosMtxImm(m, GX_PNMTX0);

    const int xs[4] = {0, 100, 100, 0};
    const int ys[4] = {0, 0, 100, 100};
    GXBegin(GX_QUADS, (GXVtxFmt)(GX_VTXFMT0 + kind), 4);
    for (int i = 0; i < 4; i++) {
        corner(kind, xs[i], ys[i]);
        GXColor4u8((u8)(240 - i * 50), (u8)(50 + kind * 30), (u8)(60 + i * 45), 255);
    }
    GXEnd();
}

static void draw(void) {
    const struct {
        GXCompType type;
        u8 frac;
    } formats[7] = {
        {GX_F32, 0}, {GX_S16, 4}, {GX_U16, 2}, {GX_S8, 0}, {GX_U8, 0}, {GX_S16, 0}, {GX_U8, 1},
    };
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    for (int i = 0; i < 7; i++) {
        GXSetVtxAttrFmt((GXVtxFmt)(GX_VTXFMT0 + i), GX_VA_POS, GX_POS_XY, formats[i].type, formats[i].frac);
        GXSetVtxAttrFmt((GXVtxFmt)(GX_VTXFMT0 + i), GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    }
    for (int i = 0; i < 7; i++) {
        cell(i, i);
    }
}

GXT_TEST(primitives, position_2d);
