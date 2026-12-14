#include <gxt/gxt.h>

static void cell(int index, f32 m[3][3]) {
    const f32 x = 20.0f + (index % 3) * 200.0f;
    const f32 y = 20.0f + (index / 3) * 230.0f;

    GXLoadNrmMtxImm3x3(m, GX_PNMTX0);

    GXLightObj light;
    GXColor lightColor = {255, 240, 220, 255};
    GXColor ambient = {30, 30, 60, 255};
    GXColor material = {230, 180, 120, 255};
    GXInitLightPos(&light, x + 80.0f, y + 90.0f, 90.0f);
    GXInitLightColor(&light, lightColor);
    GXInitLightDir(&light, 0.0f, 0.0f, -1.0f);
    GXInitLightAttn(&light, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
    GXLoadLightObjImm(&light, GX_LIGHT0);
    GXSetChanAmbColor(GX_COLOR0A0, ambient);
    GXSetChanMatColor(GX_COLOR0A0, material);
    GXSetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT0, GX_DF_CLAMP, GX_AF_NONE);

    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++) {
        GXPosition3f32(x + ((i == 1 || i == 2) ? 160.0f : 0.0f), y + ((i >= 2) ? 190.0f : 0.0f), -0.5f);
        GXNormal3f32(0.0f, 0.0f, 1.0f);
    }
    GXEnd();
}

static void draw(void) {
    gxt_vertex_format_normal();
    GXSetNumChans(1);

    f32 identity[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    f32 aboutX[3][3] = {{1, 0, 0}, {0, 0.5f, -0.866f}, {0, 0.866f, 0.5f}};
    f32 aboutY[3][3] = {{0.5f, 0, 0.866f}, {0, 1, 0}, {-0.866f, 0, 0.5f}};
    f32 flipped[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, -1}};
    f32 scaled[3][3] = {{0.5f, 0, 0}, {0, 0.5f, 0}, {0, 0, 0.5f}};
    f32 mixed[3][3] = {{0.8f, 0.6f, 0}, {-0.6f, 0.8f, 0}, {0, 0, 1}};
    cell(0, identity);
    cell(1, aboutX);
    cell(2, aboutY);
    cell(3, flipped);
    cell(4, scaled);
    cell(5, mixed);
}

GXT_TEST(lighting, normal_matrix_3x3);
