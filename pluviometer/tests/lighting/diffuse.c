#include <gxt/gxt.h>

static void cell(f32 x, f32 y, GXDiffuseFn diffuse, GXAttnFn attn, int distance, f32 cutoff, GXSpotFn spot, f32 dirZ) {
    GXLightObj light;
    GXColor lightColor = {255, 240, 220, 255};
    GXColor ambient = {30, 30, 60, 255};
    GXColor material = {230, 180, 120, 255};
    GXInitLightPos(&light, x + 40.0f, y + 30.0f, 70.0f);
    GXInitLightColor(&light, lightColor);
    GXInitLightDir(&light, 0.0f, 0.0f, dirZ);
    GXInitLightAttn(&light, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
    if (distance) {
        GXInitLightDistAttn(&light, 80.0f, 0.5f, GX_DA_GENTLE);
    }
    if (cutoff > 0.0f) {
        GXInitLightSpot(&light, cutoff, spot);
    }
    GXLoadLightObjImm(&light, GX_LIGHT0);
    GXSetChanAmbColor(GX_COLOR0A0, ambient);
    GXSetChanMatColor(GX_COLOR0A0, material);
    GXSetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT0, diffuse, attn);

    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++) {
        GXPosition3f32(x + ((i == 1 || i == 2) ? 160.0f : 0.0f), y + ((i >= 2) ? 160.0f : 0.0f), -0.5f);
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

    cell(20.0f, 20.0f, GX_DF_CLAMP, GX_AF_NONE, 0, 0.0f, GX_SP_OFF, -1.0f);
    cell(240.0f, 20.0f, GX_DF_SIGN, GX_AF_NONE, 0, 0.0f, GX_SP_OFF, -1.0f);
    cell(460.0f, 20.0f, GX_DF_NONE, GX_AF_NONE, 0, 0.0f, GX_SP_OFF, -1.0f);
    cell(20.0f, 250.0f, GX_DF_CLAMP, GX_AF_SPOT, 0, 80.0f, GX_SP_COS, -1.0f);
    cell(240.0f, 250.0f, GX_DF_CLAMP, GX_AF_SPOT, 1, 0.0f, GX_SP_OFF, -1.0f);
    cell(460.0f, 250.0f, GX_DF_CLAMP, GX_AF_SPOT, 0, 80.0f, GX_SP_COS, 1.0f);
}

GXT_TEST(lighting, diffuse);
