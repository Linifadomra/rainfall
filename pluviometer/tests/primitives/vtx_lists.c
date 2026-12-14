#include <gxt/gxt.h>

static void cell(int index, GXVtxFmt fmt, int fixed) {
    f32 m[3][4];
    gxt_identity(m);
    m[0][3] = 20.0f + (index % 3) * 200.0f;
    m[1][3] = 40.0f + (index / 3) * 200.0f;
    m[2][3] = -0.5f;
    GXLoadPosMtxImm(m, GX_PNMTX0);

    GXBegin(GX_QUADS, fmt, 4);
    const int xs[4] = {0, 160, 160, 0};
    const int ys[4] = {0, 0, 160, 160};
    for (int i = 0; i < 4; i++) {
        if (fixed) {
            GXPosition3s16((s16)(xs[i] * 4), (s16)(ys[i] * 4), 0);
        } else {
            GXPosition3f32((f32)xs[i], (f32)ys[i], 0.0f);
        }
        GXColor4u8((u8)(240 - i * 60), (u8)(60 + i * 50), (u8)(80 + (i & 1) * 140), 255);
    }
    GXEnd();
}

static void draw(void) {
    GXVtxDescList desc[] = {{GX_VA_POS, GX_DIRECT}, {GX_VA_CLR0, GX_DIRECT}, {GX_VA_NULL, GX_NONE}};
    GXClearVtxDesc();
    GXSetVtxDescv(desc);

    GXVtxAttrFmtList floats[] = {
        GXT_ATTRFMT(GX_VA_POS, GX_POS_XYZ, GX_F32, 0),
        GXT_ATTRFMT(GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0),
        GXT_ATTRFMT(GX_VA_NULL, GX_POS_XYZ, GX_F32, 0),
    };
    GXVtxAttrFmtList fixed[] = {
        GXT_ATTRFMT(GX_VA_POS, GX_POS_XYZ, GX_S16, 2),
        GXT_ATTRFMT(GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0),
        GXT_ATTRFMT(GX_VA_NULL, GX_POS_XYZ, GX_F32, 0),
    };
    GXSetVtxAttrFmtv(GX_VTXFMT0, floats);
    GXSetVtxAttrFmtv(GX_VTXFMT1, fixed);

    cell(0, GX_VTXFMT0, 0);
    cell(1, GX_VTXFMT1, 1);

    GXVtxDescList colorOnly[] = {{GX_VA_POS, GX_DIRECT}, {GX_VA_NULL, GX_NONE}};
    GXClearVtxDesc();
    GXSetVtxDescv(colorOnly);
    GXSetNumChans(1);
    GXColor tint = {90, 200, 240, 255};
    GXSetChanMatColor(GX_COLOR0A0, tint);
    GXSetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
    f32 m[3][4];
    gxt_identity(m);
    m[0][3] = 420.0f;
    m[1][3] = 40.0f;
    m[2][3] = -0.5f;
    GXLoadPosMtxImm(m, GX_PNMTX0);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(0.0f, 0.0f, 0.0f);
    GXPosition3f32(160.0f, 0.0f, 0.0f);
    GXPosition3f32(160.0f, 160.0f, 0.0f);
    GXPosition3f32(0.0f, 160.0f, 0.0f);
    GXEnd();
}

GXT_TEST(primitives, vtx_lists);
