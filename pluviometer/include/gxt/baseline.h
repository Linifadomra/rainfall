#ifndef GXT_BASELINE_H
#define GXT_BASELINE_H

#include "draw.h"

static inline void gxt_baseline(void) {
    u8 samples[12][2] = {{6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}};
    u8 passThrough[7] = {0, 0, 0, 64, 0, 0, 0};
    f32 proj[4][4];
    f32 id[3][4];
    GXColor black = {0, 0, 0, 255};
    gxt_ortho(proj);
    gxt_identity(id);

    GXSetViewport(0.0f, 0.0f, GXT_WIDTH, GXT_HEIGHT, 0.0f, 1.0f);
    GXSetScissorBoxOffset(0, 0);
    GXSetScissor(0, 0, GXT_WIDTH, GXT_HEIGHT);
    GXSetCopyFilter(GX_FALSE, samples, GX_FALSE, passThrough);
    GXSetCullMode(GX_CULL_NONE);
    GXSetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
    GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetColorUpdate(GX_TRUE);
    GXSetAlphaUpdate(GX_TRUE);
    GXSetFog(GX_FOG_NONE, 0.0f, 1.0f, 0.0f, 1.0f, black);
    GXSetZTexture(GX_ZT_DISABLE, GX_TF_Z8, 0);
    GXSetFogRangeAdj(GX_FALSE, 0, NULL);
    GXSetClipMode(GX_CLIP_ENABLE);
    GXSetCoPlanar(GX_FALSE);
    GXSetProjection(proj, GX_ORTHOGRAPHIC);
    GXLoadPosMtxImm(id, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    GXSetLineWidth(6, GX_TO_ZERO);
    GXSetPointSize(6, GX_TO_ZERO);

    gxt_vertex_format_color();
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);

    GXColor white = {255, 255, 255, 255};
    GXSetCopyClear(black, 0x00FFFFFF);
    GXSetChanAmbColor(GX_COLOR0A0, black);
    GXSetChanMatColor(GX_COLOR0A0, white);
    GXSetChanAmbColor(GX_COLOR1A1, black);
    GXSetChanMatColor(GX_COLOR1A1, white);
    GXSetChanCtrl(GX_COLOR1A1, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
    GXSetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
    GXSetDstAlpha(GX_DISABLE, 0);
    GXSetDither(GX_TRUE);

    GXSetNumIndStages(0);
    GXSetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_RED, GX_CH_GREEN, GX_CH_BLUE, GX_CH_ALPHA);
    GXSetTevSwapModeTable(GX_TEV_SWAP1, GX_CH_RED, GX_CH_RED, GX_CH_RED, GX_CH_ALPHA);
    GXSetTevSwapModeTable(GX_TEV_SWAP2, GX_CH_GREEN, GX_CH_GREEN, GX_CH_GREEN, GX_CH_ALPHA);
    GXSetTevSwapModeTable(GX_TEV_SWAP3, GX_CH_BLUE, GX_CH_BLUE, GX_CH_BLUE, GX_CH_ALPHA);
    for (int stage = 0; stage < 4; stage++) {
        GXSetTevDirect((GXTevStageID)(GX_TEVSTAGE0 + stage));
        GXSetTevSwapMode((GXTevStageID)(GX_TEVSTAGE0 + stage), GX_TEV_SWAP0, GX_TEV_SWAP0);
        GXSetTevKColorSel((GXTevStageID)(GX_TEVSTAGE0 + stage), GX_TEV_KCSEL_1);
        GXSetTevKAlphaSel((GXTevStageID)(GX_TEVSTAGE0 + stage), GX_TEV_KASEL_1);
    }
}

#endif
