#include <gxt/gxt.h>

static u32 pack(u8 r, u8 g, u8 b, u8 a) {
    return ((u32)r << 24) | ((u32)g << 16) | ((u32)b << 8) | a;
}

static void cell(int index, GXVtxFmt fmt, u8 alpha) {
    f32 m[3][4];
    gxt_identity(m);
    m[0][3] = 20.0f + (index % 3) * 200.0f;
    m[1][3] = 40.0f;
    m[2][3] = -0.5f;
    GXLoadPosMtxImm(m, GX_PNMTX0);

    const f32 xs[4] = {0.0f, 160.0f, 160.0f, 0.0f};
    const f32 ys[4] = {0.0f, 0.0f, 160.0f, 160.0f};
    GXBegin(GX_QUADS, fmt, 4);
    for (int i = 0; i < 4; i++) {
        GXPosition3f32(xs[i], ys[i], 0.0f);
        GXColor1u32(pack((u8)(250 - i * 70), (u8)(40 + i * 60), (u8)(90 + (i & 1) * 120), alpha));
    }
    GXEnd();
}

static void draw(void) {
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetVtxAttrFmt(GX_VTXFMT1, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT1, GX_VA_CLR0, GX_CLR_RGB, GX_RGBX8, 0);

    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    gxt_rect(0.0f, 0.0f, GXT_WIDTH, GXT_HEIGHT, -0.9f, 40, 40, 40, 255);
    cell(0, GX_VTXFMT0, 255);
    cell(1, GX_VTXFMT0, 110);
    cell(2, GX_VTXFMT1, 110);
}

GXT_TEST(primitives, color_entry);
