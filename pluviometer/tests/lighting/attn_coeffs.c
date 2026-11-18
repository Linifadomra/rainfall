#include <gxt/gxt.h>

static void cell(int index, f32 a0, f32 a1, f32 a2, f32 k0, f32 k1, f32 k2, f32 cutoff) {
    const f32 x = 20.0f + (index % 3) * 200.0f;
    const f32 y = 20.0f + (index / 3) * 230.0f;

    GXLightObj light;
    GXColor lightColor = {255, 240, 220, 255};
    GXColor ambient = {20, 20, 40, 255};
    GXColor material = {230, 190, 130, 255};
    GXInitLightPos(&light, x + 80.0f, y + 40.0f, 60.0f);
    GXInitLightColor(&light, lightColor);
    GXInitLightDir(&light, 0.0f, 0.3f, -1.0f);
    GXInitLightSpot(&light, cutoff, GX_SP_COS);
    GXInitLightAttnA(&light, a0, a1, a2);
    GXInitLightAttnK(&light, k0, k1, k2);
    GXLoadLightObjImm(&light, GX_LIGHT0);
    GXSetChanAmbColor(GX_COLOR0A0, ambient);
    GXSetChanMatColor(GX_COLOR0A0, material);
    GXSetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT0, GX_DF_CLAMP, GX_AF_SPOT);

    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++) {
        GXPosition3f32(x + ((i == 1 || i == 2) ? 160.0f : 0.0f), y + ((i >= 2) ? 190.0f : 0.0f), -0.5f);
        GXNormal3f32(0.0f, 0.0f, 1.0f);
    }
    GXEnd();
}

static void draw(void) {
    f32 id[3][4];
    gxt_identity(id);
    GXLoadNrmMtxImm(id, GX_PNMTX0);
    gxt_vertex_format_normal();
    GXSetNumChans(1);

    cell(0, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 90.0f);
    cell(1, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 60.0f);
    cell(2, 0.2f, 0.4f, 0.8f, 1.0f, 0.0f, 0.0f, 45.0f);
    cell(3, 1.0f, 0.0f, 0.0f, 0.6f, 0.0f, 0.00008f, 90.0f);
    cell(4, 0.0f, 1.0f, 0.0f, 1.0f, 0.004f, 0.0f, 80.0f);
    cell(5, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0004f, 30.0f);
}

GXT_TEST(lighting, attn_coeffs);
