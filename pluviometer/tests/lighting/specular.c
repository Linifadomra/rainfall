#include <gxt/gxt.h>

static void corner_normal(int i, f32 n[3]) {
    n[0] = (i == 1 || i == 2) ? 0.50252f : -0.50252f;
    n[1] = (i >= 2) ? 0.50252f : -0.50252f;
    n[2] = 0.70352f;
}

static void cell(f32 x, f32 y, f32 shininess, f32 dx, f32 dy, f32 dz) {
    GXLightObj light;
    GXColor lightColor = {255, 255, 255, 255};
    GXColor ambient = {0, 0, 0, 255};
    GXColor material = {200, 200, 200, 255};
    GXInitLightColor(&light, lightColor);
    GXInitSpecularDir(&light, dx, dy, dz);
    GXInitLightAttn(&light, 0.0f, 0.0f, 1.0f, shininess / 2.0f, 0.0f, 1.0f - shininess / 2.0f);
    GXLoadLightObjImm(&light, GX_LIGHT0);
    GXSetChanAmbColor(GX_COLOR0A0, ambient);
    GXSetChanMatColor(GX_COLOR0A0, material);
    GXSetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT0, GX_DF_NONE, GX_AF_SPEC);

    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++) {
        f32 n[3];
        corner_normal(i, n);
        GXPosition3f32(x + ((i == 1 || i == 2) ? 160.0f : 0.0f), y + ((i >= 2) ? 160.0f : 0.0f), -0.5f);
        GXNormal3f32(n[0], n[1], n[2]);
    }
    GXEnd();
}

static void draw(void) {
    f32 id[3][4];
    gxt_identity(id);
    GXLoadNrmMtxImm(id, GX_PNMTX0);
    gxt_vertex_format_normal();
    GXSetNumChans(1);

    cell(20.0f, 20.0f, 4.0f, 0.0f, 0.0f, -1.0f);
    cell(240.0f, 20.0f, 16.0f, 0.0f, 0.0f, -1.0f);
    cell(460.0f, 20.0f, 64.0f, 0.0f, 0.0f, -1.0f);
    cell(20.0f, 250.0f, 16.0f, -0.5f, -0.5f, -0.7f);
    cell(240.0f, 250.0f, 16.0f, 0.5f, -0.3f, -0.8f);
    cell(460.0f, 250.0f, 32.0f, 0.0f, -0.7f, -0.7f);
}

GXT_TEST(lighting, specular);
