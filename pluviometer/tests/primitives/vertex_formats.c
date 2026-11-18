#include <gxt/gxt.h>

static void position(int kind, int x, int y) {
    switch (kind) {
    case 0: GXPosition3s16((s16)(x * 16), (s16)(y * 16), 0); break;
    case 1: GXPosition3u8((u8)x, (u8)y, 0); break;
    case 2: GXPosition3s8((s8)x, (s8)y, 0); break;
    case 3: GXPosition3f32((f32)x, (f32)y, 0.0f); break;
    case 4: GXPosition3s16((s16)x, (s16)y, 0); break;
    case 5: GXPosition3s16((s16)(x * 128), (s16)(y * 128), 0); break;
    default: GXPosition3u16((u16)(x * 4), (u16)(y * 4), 0); break;
    }
}

static void color(int kind, int corner) {
    const u8 r = (u8)(220 - corner * 40);
    const u8 g = (u8)(60 + corner * 50);
    const u8 b = (u8)(40 + corner * 20);
    switch (kind) {
    case 0: GXColor4u8(r, g, b, 255); break;
    case 1: GXColor3u8(r, g, b); break;
    case 2: GXColor4u8(r, g, b, 0); break;
    case 3: GXColor1u16((u16)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3))); break;
    default: GXColor1u16((u16)(((r >> 4) << 12) | ((g >> 4) << 8) | ((b >> 4) << 4) | 15)); break;
    }
}

static void cell(int index, GXVtxFmt fmt, int posKind, int colorKind) {
    f32 m[3][4];
    gxt_identity(m);
    m[0][3] = 20.0f + (index % 4) * 150.0f;
    m[1][3] = 40.0f + (index / 4) * 200.0f;
    m[2][3] = -0.5f;
    GXLoadPosMtxImm(m, GX_PNMTX0);

    GXBegin(GX_QUADS, fmt, 4);
    const int xs[4] = {0, 100, 100, 0};
    const int ys[4] = {0, 0, 100, 100};
    for (int i = 0; i < 4; i++) {
        position(posKind, xs[i], ys[i]);
        color(colorKind, i);
    }
    GXEnd();
}

static void draw(void) {
    const struct {
        GXCompType posType;
        u8 posFrac;
        GXCompCnt colorCnt;
        GXCompType colorType;
    } formats[8] = {
        {GX_S16, 4, GX_CLR_RGBA, GX_RGBA8}, {GX_U8, 0, GX_CLR_RGB, GX_RGB8},   {GX_S8, 0, GX_CLR_RGB, GX_RGBX8},
        {GX_F32, 0, GX_CLR_RGB, GX_RGB565}, {GX_S16, 0, GX_CLR_RGBA, GX_RGBA4}, {GX_S16, 7, GX_CLR_RGB, GX_RGB565},
        {GX_U16, 2, GX_CLR_RGBA, GX_RGBA8}, {GX_F32, 0, GX_CLR_RGBA, GX_RGBA8},
    };
    const int posKinds[8] = {0, 1, 2, 3, 4, 5, 6, 3};
    const int colorKinds[8] = {0, 1, 2, 3, 4, 3, 0, 0};
    for (int i = 0; i < 8; i++) {
        GXSetVtxAttrFmt((GXVtxFmt)(GX_VTXFMT0 + i), GX_VA_POS, GX_POS_XYZ, formats[i].posType, formats[i].posFrac);
        GXSetVtxAttrFmt((GXVtxFmt)(GX_VTXFMT0 + i), GX_VA_CLR0, formats[i].colorCnt, formats[i].colorType, 0);
    }
    for (int i = 0; i < 8; i++) {
        cell(i, (GXVtxFmt)(GX_VTXFMT0 + i), posKinds[i], colorKinds[i]);
    }
}

GXT_TEST(primitives, vertex_formats);
