#include <gxt/gxt.h>

static void setup_format(void) {
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_NRM, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR1, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_NRM, GX_NRM_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR1, GX_CLR_RGBA, GX_RGBA8, 0);
}

static void lights(f32 x, f32 y) {
    GXLightObj l0;
    GXLightObj l1;
    GXColor warm = {255, 230, 200, 255};
    GXColor cool = {120, 170, 255, 255};
    GXInitLightPos(&l0, x + 30.0f, y + 30.0f, 70.0f);
    GXInitLightColor(&l0, warm);
    GXInitLightAttn(&l0, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
    GXInitLightPos(&l1, x + 130.0f, y + 130.0f, 70.0f);
    GXInitLightColor(&l1, cool);
    GXInitLightAttn(&l1, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
    GXLoadLightObjImm(&l0, GX_LIGHT0);
    GXLoadLightObjImm(&l1, GX_LIGHT1);
}

static void quad(f32 x, f32 y) {
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++) {
        GXPosition3f32(x + ((i == 1 || i == 2) ? 160.0f : 0.0f), y + ((i >= 2) ? 160.0f : 0.0f), -0.5f);
        GXNormal3f32((i == 1 || i == 2) ? 0.50252f : -0.50252f, (i >= 2) ? 0.50252f : -0.50252f, 0.70352f);
        GXColor4u8((u8)(220 - i * 50), (u8)(80 + i * 40), (u8)(60 + i * 20), 255);
        GXColor4u8((u8)(40 + i * 60), (u8)(200 - i * 30), (u8)(120 + i * 25), 255);
    }
    GXEnd();
}

static void second_stage(int multiply) {
    GXSetNumTevStages(2);
    GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR1A1);
    GXSetTevColorIn(GX_TEVSTAGE1, multiply ? GX_CC_ZERO : GX_CC_RASC, multiply ? GX_CC_RASC : GX_CC_ZERO,
                    multiply ? GX_CC_CPREV : GX_CC_ZERO, multiply ? GX_CC_ZERO : GX_CC_CPREV);
    GXSetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
    GXSetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
}

static void cell(int index) {
    const f32 x = 20.0f + (index % 3) * 210.0f;
    const f32 y = 20.0f + (index / 3) * 230.0f;
    GXColor ambient = {40, 40, 70, 255};
    GXColor material = {200, 170, 130, 255};
    GXSetChanAmbColor(GX_COLOR0A0, ambient);
    GXSetChanMatColor(GX_COLOR0A0, material);
    GXSetChanAmbColor(GX_COLOR1A1, ambient);
    GXSetChanMatColor(GX_COLOR1A1, material);
    GXSetNumTevStages(1);
    GXSetNumChans(1);
    lights(x, y);

    switch (index) {
    case 0:
        GXSetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT0, GX_DF_CLAMP, GX_AF_NONE);
        break;
    case 1:
        GXSetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT0, GX_DF_CLAMP, GX_AF_NONE);
        break;
    case 2:
        GXSetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_VTX, GX_SRC_REG, GX_LIGHT0, GX_DF_CLAMP, GX_AF_NONE);
        break;
    case 3:
        GXSetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT0 | GX_LIGHT1, GX_DF_CLAMP, GX_AF_NONE);
        break;
    case 4:
        GXSetNumChans(2);
        GXSetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT0, GX_DF_CLAMP, GX_AF_NONE);
        GXSetChanCtrl(GX_COLOR1A1, GX_ENABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT1, GX_DF_CLAMP, GX_AF_NONE);
        second_stage(0);
        break;
    default:
        GXSetNumChans(2);
        GXSetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT0, GX_DF_CLAMP, GX_AF_NONE);
        GXSetChanCtrl(GX_COLOR1A1, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
        second_stage(1);
        break;
    }
    quad(x, y);
}

static void draw(void) {
    f32 id[3][4];
    gxt_identity(id);
    GXLoadNrmMtxImm(id, GX_PNMTX0);
    setup_format();
    for (int i = 0; i < 6; i++) {
        cell(i);
    }
}

GXT_TEST(lighting, channel_sources);
