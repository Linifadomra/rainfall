#include <gxt/gxt.h>

static u8 normals[4 * 6] __attribute__((aligned(32)));
static int built;

static void put16(u8* p, int v) {
    p[0] = (u8)(v >> 8);
    p[1] = (u8)v;
}

static void build(void) {
    const f32 n[4][3] = {{-0.5f, -0.5f, 0.7071f}, {0.5f, -0.5f, 0.7071f}, {0.5f, 0.5f, 0.7071f}, {-0.5f, 0.5f, 0.7071f}};
    for (int i = 0; i < 4; i++) {
        for (int c = 0; c < 3; c++) {
            put16(normals + i * 6 + c * 2, (int)(n[i][c] * 16384.0f));
        }
    }
    gxt_flush(normals, sizeof(normals));
}

static void cell(f32 x, int wide) {
    GXLightObj light;
    GXColor lightColor = {255, 240, 220, 255};
    GXInitLightPos(&light, x + 20.0f, 80.0f, 90.0f);
    GXInitLightColor(&light, lightColor);
    GXInitLightDir(&light, 0.0f, 0.0f, -1.0f);
    GXInitLightAttn(&light, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
    GXLoadLightObjImm(&light, GX_LIGHT0);

    const f32 xs[4] = {x, x + 160.0f, x + 160.0f, x};
    const f32 ys[4] = {60.0f, 60.0f, 220.0f, 220.0f};
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++) {
        GXPosition3f32(xs[i], ys[i], -0.5f);
        if (wide) {
            GXNormal1x16((u16)i);
        } else {
            GXNormal1x8((u8)i);
        }
    }
    GXEnd();
}

static void draw(void) {
    if (!built) {
        build();
        built = 1;
    }
    f32 id[3][4];
    gxt_identity(id);
    GXLoadNrmMtxImm(id, GX_PNMTX0);

    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_NRM, GX_INDEX8);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_NRM, GX_NRM_XYZ, GX_S16, 14);
    GXSetArray(GX_VA_NRM, normals, 6);
    GXInvalidateVtxCache();

    GXColor ambient = {30, 30, 60, 255};
    GXColor material = {230, 180, 120, 255};
    GXSetNumChans(1);
    GXSetChanAmbColor(GX_COLOR0A0, ambient);
    GXSetChanMatColor(GX_COLOR0A0, material);
    GXSetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT0, GX_DF_CLAMP, GX_AF_NONE);

    cell(20.0f, 0);
    GXSetVtxDesc(GX_VA_NRM, GX_INDEX16);
    cell(240.0f, 1);
}

GXT_TEST_NO_DISPLAY_LIST(lighting, normal_index);
