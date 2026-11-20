#include <gxt/gxt.h>

static void cell(int index, f32 nx, f32 ny, f32 nz, f32 hx, f32 hy, f32 hz, f32 shininess) {
    const f32 x = 20.0f + (index % 3) * 200.0f;
    const f32 y = 20.0f + (index / 3) * 230.0f;

    GXLightObj light;
    GXColor lightColor = {255, 255, 255, 255};
    GXColor ambient = {0, 0, 0, 255};
    GXColor material = {200, 200, 200, 255};
    GXInitLightColor(&light, lightColor);
    GXInitSpecularDirHA(&light, nx, ny, nz, hx, hy, hz);
    GXInitLightAttnA(&light, 0.0f, 0.0f, 1.0f);
    GXInitLightAttnK(&light, shininess / 2.0f, 0.0f, 1.0f - shininess / 2.0f);
    GXLoadLightObjImm(&light, GX_LIGHT0);
    GXSetChanAmbColor(GX_COLOR0A0, ambient);
    GXSetChanMatColor(GX_COLOR0A0, material);
    GXSetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT0, GX_DF_NONE, GX_AF_SPEC);

    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++) {
        GXPosition3f32(x + ((i == 1 || i == 2) ? 160.0f : 0.0f), y + ((i >= 2) ? 190.0f : 0.0f), -0.5f);
        GXNormal3f32(((i == 1 || i == 2) ? 0.5f : -0.5f), ((i >= 2) ? 0.5f : -0.5f), 0.7071f);
    }
    GXEnd();
}

static void draw(void) {
    f32 id[3][4];
    gxt_identity(id);
    GXLoadNrmMtxImm(id, GX_PNMTX0);
    gxt_vertex_format_normal();
    GXSetNumChans(1);

    cell(0, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f, 1.0f, 16.0f);
    cell(1, 0.0f, 0.0f, -1.0f, 0.3f, 0.0f, 0.95f, 16.0f);
    cell(2, 0.0f, 0.0f, -1.0f, 0.0f, -0.4f, 0.9f, 16.0f);
    cell(3, 0.3f, -0.3f, -0.9f, 0.2f, -0.2f, 0.95f, 8.0f);
    cell(4, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f, 1.0f, 64.0f);
    cell(5, 0.5f, 0.0f, -0.85f, -0.3f, 0.3f, 0.9f, 32.0f);
}

GXT_TEST(lighting, specular_ha);
