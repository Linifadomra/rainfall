#include <gxt/gxt.h>

static void normal(int kind, f32 x, f32 y, f32 z) {
    switch (kind) {
    case 0: GXNormal3f32(x, y, z); break;
    case 1: GXNormal3s16((s16)(x * 16384.0f), (s16)(y * 16384.0f), (s16)(z * 16384.0f)); break;
    default: GXNormal3s8((s8)(x * 64.0f), (s8)(y * 64.0f), (s8)(z * 64.0f)); break;
    }
}

static void cell(int index, int kind) {
    const GXVtxFmt fmt = (GXVtxFmt)(GX_VTXFMT0 + kind);
    const f32 x = 20.0f + (index % 3) * 200.0f;
    const f32 y = 60.0f;

    GXLightObj light;
    GXColor lightColor = {255, 240, 220, 255};
    GXInitLightPos(&light, x + 20.0f, y + 20.0f, 90.0f);
    GXInitLightColor(&light, lightColor);
    GXInitLightDir(&light, 0.0f, 0.0f, -1.0f);
    GXInitLightAttn(&light, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
    GXLoadLightObjImm(&light, GX_LIGHT0);

    const f32 xs[4] = {x, x + 160.0f, x + 160.0f, x};
    const f32 ys[4] = {y, y, y + 160.0f, y + 160.0f};
    const f32 nx[4] = {-0.5f, 0.5f, 0.5f, -0.5f};
    const f32 ny[4] = {-0.5f, -0.5f, 0.5f, 0.5f};
    GXBegin(GX_QUADS, fmt, 4);
    for (int i = 0; i < 4; i++) {
        GXPosition3f32(xs[i], ys[i], -0.5f);
        normal(kind, nx[i], ny[i], 0.7071f);
    }
    GXEnd();
}

static void draw(void) {
    f32 id[3][4];
    gxt_identity(id);
    GXLoadNrmMtxImm(id, GX_PNMTX0);

    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_NRM, GX_DIRECT);
    const struct {
        GXCompType type;
        u8 frac;
    } formats[3] = {{GX_F32, 0}, {GX_S16, 14}, {GX_S8, 6}};
    for (int i = 0; i < 3; i++) {
        GXSetVtxAttrFmt((GXVtxFmt)(GX_VTXFMT0 + i), GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
        GXSetVtxAttrFmt((GXVtxFmt)(GX_VTXFMT0 + i), GX_VA_NRM, GX_NRM_XYZ, formats[i].type, formats[i].frac);
    }

    GXColor ambient = {30, 30, 60, 255};
    GXColor material = {230, 180, 120, 255};
    GXSetNumChans(1);
    GXSetChanAmbColor(GX_COLOR0A0, ambient);
    GXSetChanMatColor(GX_COLOR0A0, material);
    GXSetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT0, GX_DF_CLAMP, GX_AF_NONE);

    for (int i = 0; i < 3; i++) {
        cell(i, i);
    }
}

GXT_TEST(lighting, normal_entry);
