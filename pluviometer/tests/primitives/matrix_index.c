#include <gxt/gxt.h>

static void load(GXPosNrmMtx slot, f32 dx, f32 dy, f32 scale) {
    f32 m[3][4];
    gxt_identity(m);
    m[0][0] = scale;
    m[1][1] = scale;
    m[0][3] = dx;
    m[1][3] = dy;
    m[2][3] = -0.5f;
    GXLoadPosMtxImm(m, slot);
}

static void vertex(GXPosNrmMtx slot, f32 x, f32 y, u8 r, u8 g, u8 b) {
    GXMatrixIndex1u8((u8)slot);
    GXPosition3f32(x, y, 0.0f);
    GXColor4u8(r, g, b, 255);
}

static void draw(void) {
    load(GX_PNMTX0, 20.0f, 40.0f, 1.0f);
    load(GX_PNMTX1, 240.0f, 40.0f, 1.0f);
    load(GX_PNMTX2, 20.0f, 250.0f, 0.5f);
    load(GX_PNMTX3, 400.0f, 250.0f, 1.5f);

    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_PNMTXIDX, GX_DIRECT);
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);

    const GXPosNrmMtx slots[4] = {GX_PNMTX0, GX_PNMTX1, GX_PNMTX2, GX_PNMTX3};
    for (int i = 0; i < 4; i++) {
        GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
        vertex(slots[i], 0.0f, 0.0f, 250, 80, 60);
        vertex(slots[i], 120.0f, 0.0f, 60, 220, 90);
        vertex(slots[i], 0.0f, 120.0f, 70, 90, 250);
        GXEnd();
    }

    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    vertex(GX_PNMTX0, 300.0f, 250.0f, 255, 220, 60);
    vertex(GX_PNMTX1, 300.0f, 250.0f, 60, 220, 255);
    vertex(GX_PNMTX1, 300.0f, 300.0f, 255, 60, 220);
    vertex(GX_PNMTX0, 300.0f, 300.0f, 120, 255, 120);
    GXEnd();
}

GXT_TEST(primitives, matrix_index);
