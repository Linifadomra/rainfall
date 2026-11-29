#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/log.h"

namespace rainfall::gx {

void Device::GXSetTevOp(GXTevStageID id, GXTevMode mode) {
    if (id >= GX_MAX_TEVSTAGE) return;
    GXTevColorArg defcolor = (id == GX_TEVSTAGE0) ? GX_CC_RASC : GX_CC_CPREV;
    GXTevAlphaArg defalpha = (id == GX_TEVSTAGE0) ? GX_CA_RASA : GX_CA_APREV;

    switch (mode) {
        case GX_MODULATE:
            GXSetTevColorIn(id, GX_CC_ZERO, GX_CC_TEXC, defcolor, GX_CC_ZERO);
            GXSetTevAlphaIn(id, GX_CA_ZERO, GX_CA_TEXA, defalpha, GX_CA_ZERO);
            break;
        case GX_DECAL:
            GXSetTevColorIn(id, defcolor, GX_CC_TEXC, GX_CC_TEXA, GX_CC_ZERO);
            GXSetTevAlphaIn(id, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, defalpha);
            break;
        case GX_BLEND:
            GXSetTevColorIn(id, defcolor, GX_CC_ONE, GX_CC_TEXC, GX_CC_ZERO);
            GXSetTevAlphaIn(id, GX_CA_ZERO, GX_CA_TEXA, defalpha, GX_CA_RASA);
            break;
        case GX_REPLACE:
            GXSetTevColorIn(id, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_TEXC);
            GXSetTevAlphaIn(id, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_TEXA);
            break;
        case GX_PASSCLR:
            GXSetTevColorIn(id, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, defcolor);
            GXSetTevAlphaIn(id, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, defalpha);
            break;
        default:
            GXSetTevColorIn(id, GX_CC_ZERO, GX_CC_TEXC, defcolor, GX_CC_ZERO);
            GXSetTevAlphaIn(id, GX_CA_ZERO, GX_CA_TEXA, defalpha, GX_CA_ZERO);
            break;
    }
    GXSetTevColorOp(id, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaOp(id, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
}

void Device::GXSetTevColorIn(GXTevStageID stage, GXTevColorArg a, GXTevColorArg b, GXTevColorArg c, GXTevColorArg d) {
    if (stage < GX_MAX_TEVSTAGE) {
        rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetTevColorIn);
        rainfall::gx::cmdWriteU8((u8)stage);
        rainfall::gx::cmdWriteU8((u8)a);
        rainfall::gx::cmdWriteU8((u8)b);
        rainfall::gx::cmdWriteU8((u8)c);
        rainfall::gx::cmdWriteU8((u8)d);
        m_submitState.tevStages[stage].colorIn.a = a;
        m_submitState.tevStages[stage].colorIn.b = b;
        m_submitState.tevStages[stage].colorIn.c = c;
        m_submitState.tevStages[stage].colorIn.d = d;
        state::setDirty(&m_submitState, gx::dirty::Tev);
    }
}

void Device::GXSetTevAlphaIn(GXTevStageID stage, GXTevAlphaArg a, GXTevAlphaArg b, GXTevAlphaArg c, GXTevAlphaArg d) {
    if (stage < GX_MAX_TEVSTAGE) {
        rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetTevAlphaIn);
        rainfall::gx::cmdWriteU8((u8)stage);
        rainfall::gx::cmdWriteU8((u8)a);
        rainfall::gx::cmdWriteU8((u8)b);
        rainfall::gx::cmdWriteU8((u8)c);
        rainfall::gx::cmdWriteU8((u8)d);
        m_submitState.tevStages[stage].alphaIn.a = a;
        m_submitState.tevStages[stage].alphaIn.b = b;
        m_submitState.tevStages[stage].alphaIn.c = c;
        m_submitState.tevStages[stage].alphaIn.d = d;
        state::setDirty(&m_submitState, gx::dirty::Tev);
    }
}

void Device::GXSetTevColorOp(GXTevStageID stage, GXTevOp op, GXTevBias bias, GXTevScale scale, GXBool clamp, GXTevRegID out_reg) {
    if (stage < GX_MAX_TEVSTAGE) {
        rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetTevColorOp);
        rainfall::gx::cmdWriteU8((u8)stage);
        rainfall::gx::cmdWriteU8((u8)op);
        rainfall::gx::cmdWriteU8((u8)bias);
        rainfall::gx::cmdWriteU8((u8)scale);
        rainfall::gx::cmdWriteU8((u8)clamp);
        rainfall::gx::cmdWriteU8((u8)out_reg);
        m_submitState.tevStages[stage].colorOp.op = op;
        m_submitState.tevStages[stage].colorOp.bias = bias;
        m_submitState.tevStages[stage].colorOp.scale = scale;
        m_submitState.tevStages[stage].colorOp.clamp = clamp;
        m_submitState.tevStages[stage].colorOp.outReg = out_reg;
        state::setDirty(&m_submitState, gx::dirty::Tev);
    }
}

void Device::GXSetTevAlphaOp(GXTevStageID stage, GXTevOp op, GXTevBias bias, GXTevScale scale, GXBool clamp, GXTevRegID out_reg) {
    if (stage < GX_MAX_TEVSTAGE) {
        rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetTevAlphaOp);
        rainfall::gx::cmdWriteU8((u8)stage);
        rainfall::gx::cmdWriteU8((u8)op);
        rainfall::gx::cmdWriteU8((u8)bias);
        rainfall::gx::cmdWriteU8((u8)scale);
        rainfall::gx::cmdWriteU8((u8)clamp);
        rainfall::gx::cmdWriteU8((u8)out_reg);
        m_submitState.tevStages[stage].alphaOp.op = op;
        m_submitState.tevStages[stage].alphaOp.bias = bias;
        m_submitState.tevStages[stage].alphaOp.scale = scale;
        m_submitState.tevStages[stage].alphaOp.clamp = clamp;
        m_submitState.tevStages[stage].alphaOp.outReg = out_reg;
        state::setDirty(&m_submitState, gx::dirty::Tev);
    }
}

void Device::GXSetTevColor(GXTevRegID id, GXColor color) {
    if (id < GX_MAX_TEVREG) {
        rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetTevColor);
        rainfall::gx::cmdWriteU8((u8)id);
        rainfall::gx::cmdWriteData(&color, sizeof(color));
        m_submitState.tevRegs[id].r = color.r;
        m_submitState.tevRegs[id].g = color.g;
        m_submitState.tevRegs[id].b = color.b;
        m_submitState.tevRegs[id].a = color.a;
        state::setDirty(&m_submitState, gx::dirty::Tev);
    }
}

void Device::GXSetTevColorS10(GXTevRegID id, GXColorS10 color) {
    if (id < GX_MAX_TEVREG) {
        rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetTevColorS10);
        rainfall::gx::cmdWriteU8((u8)id);
        rainfall::gx::cmdWriteData(&color, sizeof(color));
        m_submitState.tevRegs[id].r = color.r;
        m_submitState.tevRegs[id].g = color.g;
        m_submitState.tevRegs[id].b = color.b;
        m_submitState.tevRegs[id].a = color.a;
        state::setDirty(&m_submitState, gx::dirty::Tev);
    }
}

void Device::GXSetTevKColor(GXTevKColorID id, GXColor color) {
    if (id < GX_MAX_KCOLOR) {
        rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetTevKcolor);
        rainfall::gx::cmdWriteU8((u8)id);
        rainfall::gx::cmdWriteData(&color, sizeof(color));
        m_submitState.tevKColors[id].r = color.r;
        m_submitState.tevKColors[id].g = color.g;
        m_submitState.tevKColors[id].b = color.b;
        m_submitState.tevKColors[id].a = color.a;
        state::setDirty(&m_submitState, gx::dirty::Tev);
    }
}

void Device::GXSetTevKColorSel(GXTevStageID stage, GXTevKColorSel sel) {
    if (stage < GX_MAX_TEVSTAGE) {
        rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetTevKcolorSel);
        rainfall::gx::cmdWriteU8((u8)stage);
        rainfall::gx::cmdWriteU8((u8)sel);
        m_submitState.tevStages[stage].kcSel = sel;
        state::setDirty(&m_submitState, gx::dirty::Tev);
    }
}

void Device::GXSetTevKAlphaSel(GXTevStageID stage, GXTevKAlphaSel sel) {
    if (stage < GX_MAX_TEVSTAGE) {
        rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetTevKalphaSel);
        rainfall::gx::cmdWriteU8((u8)stage);
        rainfall::gx::cmdWriteU8((u8)sel);
        m_submitState.tevStages[stage].kaSel = sel;
        state::setDirty(&m_submitState, gx::dirty::Tev);
    }
}

void Device::GXSetTevSwapMode(GXTevStageID stage, GXTevSwapSel ras_sel, GXTevSwapSel tex_sel) {
    if (stage < GX_MAX_TEVSTAGE) {
        ras_sel = (GXTevSwapSel)((u8)ras_sel & 0x3);
        tex_sel = (GXTevSwapSel)((u8)tex_sel & 0x3);
        rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetTevSwapMode);
        rainfall::gx::cmdWriteU8((u8)stage);
        rainfall::gx::cmdWriteU8((u8)ras_sel);
        rainfall::gx::cmdWriteU8((u8)tex_sel);
        m_submitState.tevStages[stage].rasSwap = ras_sel;
        m_submitState.tevStages[stage].texSwap = tex_sel;
        state::setDirty(&m_submitState, gx::dirty::Tev);
    }
}

void Device::GXSetTevSwapModeTable(GXTevSwapSel table, GXTevColorChan red, GXTevColorChan green, GXTevColorChan blue, GXTevColorChan alpha) {
    if (table < GX_MAX_TEVSWAP) {
        rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetTevSwapModeTable);
        rainfall::gx::cmdWriteU8((u8)table);
        rainfall::gx::cmdWriteU8((u8)red);
        rainfall::gx::cmdWriteU8((u8)green);
        rainfall::gx::cmdWriteU8((u8)blue);
        rainfall::gx::cmdWriteU8((u8)alpha);
        m_submitState.tevSwapTable[table].red = red;
        m_submitState.tevSwapTable[table].green = green;
        m_submitState.tevSwapTable[table].blue = blue;
        m_submitState.tevSwapTable[table].alpha = alpha;
        state::setDirty(&m_submitState, gx::dirty::Tev);
    }
}

void Device::GXSetTevClampMode() { rainfall::logging::stub(); }

void Device::GXSetTevOrder(GXTevStageID stage, GXTexCoordID coord, GXTexMapID map, GXChannelID color) {
    if (stage < GX_MAX_TEVSTAGE) {
        rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetTevOrder);
        rainfall::gx::cmdWriteU8((u8)stage);
        rainfall::gx::cmdWriteU8((u8)coord);
        rainfall::gx::cmdWriteU8((u8)map);
        rainfall::gx::cmdWriteU8((u8)color);
        m_submitState.tevStages[stage].texCoordId = coord;
        m_submitState.tevStages[stage].texMapId = map;
        m_submitState.tevStages[stage].channelId = color;
        RefreshTexCoordScaleRegs();
        state::setDirty(&m_submitState, gx::dirty::Tev);
    }
}

void Device::GXSetNumTevStages(u8 nStages) {
    if (nStages <= GX_MAX_TEVSTAGE) {
        rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetNumTevStages);
        rainfall::gx::cmdWriteU8(nStages);
        m_submitState.numTevStages = nStages;
        state::setDirty(&m_submitState, gx::dirty::Tev);
    }
}

void Device::GXSetAlphaCompare(GXCompare comp0, u8 ref0, GXAlphaOp op, GXCompare comp1, u8 ref1) {
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetAlphaCompare);
    rainfall::gx::cmdWriteU8((u8)comp0);
    rainfall::gx::cmdWriteU8(ref0);
    rainfall::gx::cmdWriteU8((u8)op);
    rainfall::gx::cmdWriteU8((u8)comp1);
    rainfall::gx::cmdWriteU8(ref1);
    m_submitState.alphaCompare.comp0 = comp0;
    m_submitState.alphaCompare.ref0 = ref0;
    m_submitState.alphaCompare.op = op;
    m_submitState.alphaCompare.comp1 = comp1;
    m_submitState.alphaCompare.ref1 = ref1;
    state::setDirty(&m_submitState, gx::dirty::Alpha);
}

void Device::GXSetZTexture(GXZTexOp op, GXTexFmt fmt, u32 bias) {
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetZtexture);
    rainfall::gx::cmdWriteU8((u8)op);
    rainfall::gx::cmdWriteU8((u8)fmt);
    rainfall::gx::cmdWriteU32(bias);
    m_submitState.zTexture.op = op;
    m_submitState.zTexture.fmt = fmt;
    m_submitState.zTexture.bias = bias;
    state::setDirty(&m_submitState, gx::dirty::Ztex);
}

void Device::GXSetNumIndStages(u8 nIndStages) {
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetNumIndStages);
    rainfall::gx::cmdWriteU8(nIndStages);
    m_submitState.numIndStages = nIndStages;
    state::setDirty(&m_submitState, gx::dirty::Indirect);
}

void Device::GXSetIndTexOrder(GXIndTexStageID ind_stage, GXTexCoordID tex_coord, GXTexMapID tex_map) {
    if (ind_stage >= GX_MAX_INDTEXSTAGE) return;
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetIndTexOrder);
    rainfall::gx::cmdWriteU8((u8)ind_stage);
    rainfall::gx::cmdWriteU8((u8)tex_coord);
    rainfall::gx::cmdWriteU8((u8)tex_map);
    m_submitState.indStages[ind_stage].texCoordId = tex_coord;
    m_submitState.indStages[ind_stage].texMapId = tex_map;
    RefreshTexCoordScaleRegs();
    state::setDirty(&m_submitState, gx::dirty::Indirect);
}

void Device::GXSetIndTexCoordScale(GXIndTexStageID ind_stage, GXIndTexScale scale_s, GXIndTexScale scale_t) {
    if (ind_stage >= GX_MAX_INDTEXSTAGE) return;
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetIndTexCoordScale);
    rainfall::gx::cmdWriteU8((u8)ind_stage);
    rainfall::gx::cmdWriteU8((u8)scale_s);
    rainfall::gx::cmdWriteU8((u8)scale_t);
    m_submitState.indStages[ind_stage].scaleS = scale_s;
    m_submitState.indStages[ind_stage].scaleT = scale_t;
    state::setDirty(&m_submitState, gx::dirty::Indirect);
}

void Device::GXSetIndTexMtx(GXIndTexMtxID mtx_id, f32 offset[2][3], s8 scale_exp) {
    if (mtx_id < GX_ITM_0 || mtx_id > GX_ITM_2) return;
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetIndTexMtx);
    rainfall::gx::cmdWriteU8((u8)mtx_id);
    rainfall::gx::cmdWriteData(offset, sizeof(f32) * 6);
    rainfall::gx::cmdWriteS8(scale_exp);
    u32 idx = (u32)(mtx_id - GX_ITM_0);
    for (int r = 0; r < 2; r++) {
        for (int c = 0; c < 3; c++) {
            // quantized
            m_submitState.indTexMtx[idx].mtx[r][c] = (f32)(int)(offset[r][c] * 1024.0f) * (1.0f / 1024.0f);
        }
    }
    m_submitState.indTexMtx[idx].scaleExp = (s8)((((s32)scale_exp + 17) & 0x1F) - 17);
    state::setDirty(&m_submitState, gx::dirty::Indirect);
}

void Device::GXSetTevDirect(GXTevStageID tev_stage) {
    if (tev_stage >= GX_MAX_TEVSTAGE) return;
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetTevDirect);
    rainfall::gx::cmdWriteU8((u8)tev_stage);
    m_submitState.tevStages[tev_stage].indTexStage = GX_INDTEXSTAGE0;
    m_submitState.tevStages[tev_stage].indTexFormat = GX_ITF_8;
    m_submitState.tevStages[tev_stage].indTexBiasSel = GX_ITB_NONE;
    m_submitState.tevStages[tev_stage].indTexAlphaSel = GX_ITBA_OFF;
    m_submitState.tevStages[tev_stage].indTexMtxId = GX_ITM_OFF;
    m_submitState.tevStages[tev_stage].indTexWrapS = GX_ITW_OFF;
    m_submitState.tevStages[tev_stage].indTexWrapT = GX_ITW_OFF;
    m_submitState.tevStages[tev_stage].indTexAddPrev = GX_FALSE;
    m_submitState.tevStages[tev_stage].indTexUseOrigLOD = GX_FALSE;
    state::setDirty(&m_submitState, gx::dirty::Tev | gx::dirty::Indirect);
}

void Device::GXSetTevIndirect(GXTevStageID tev_stage, GXIndTexStageID ind_stage, GXIndTexFormat format, GXIndTexBiasSel bias_sel, GXIndTexMtxID matrix_sel, GXIndTexWrap wrap_s, GXIndTexWrap wrap_t, GXBool add_prev, GXBool utc_lod, GXIndTexAlphaSel alpha_sel) {
    if (tev_stage >= GX_MAX_TEVSTAGE) return;
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetTevIndirect);
    rainfall::gx::cmdWriteU8((u8)tev_stage);
    rainfall::gx::cmdWriteU8((u8)ind_stage);
    rainfall::gx::cmdWriteU8((u8)format);
    rainfall::gx::cmdWriteU8((u8)bias_sel);
    rainfall::gx::cmdWriteU8((u8)matrix_sel);
    rainfall::gx::cmdWriteU8((u8)wrap_s);
    rainfall::gx::cmdWriteU8((u8)wrap_t);
    rainfall::gx::cmdWriteU8((u8)add_prev);
    rainfall::gx::cmdWriteU8((u8)utc_lod);
    rainfall::gx::cmdWriteU8((u8)alpha_sel);
    m_submitState.tevStages[tev_stage].indTexStage = ind_stage;
    m_submitState.tevStages[tev_stage].indTexFormat = format;
    m_submitState.tevStages[tev_stage].indTexBiasSel = bias_sel;
    m_submitState.tevStages[tev_stage].indTexMtxId = matrix_sel;
    m_submitState.tevStages[tev_stage].indTexWrapS = wrap_s;
    m_submitState.tevStages[tev_stage].indTexWrapT = wrap_t;
    m_submitState.tevStages[tev_stage].indTexAddPrev = add_prev;
    m_submitState.tevStages[tev_stage].indTexUseOrigLOD = utc_lod;
    m_submitState.tevStages[tev_stage].indTexAlphaSel = alpha_sel;
    state::setDirty(&m_submitState, gx::dirty::Indirect);
}

void Device::GXSetTevIndWarp(GXTevStageID tev_stage, GXIndTexStageID ind_stage, u8 signed_offset, u8 replace_mode, GXIndTexMtxID matrix_sel) {
    GXIndTexWrap wrap = replace_mode ? GX_ITW_0 : GX_ITW_OFF;
    GXIndTexBiasSel bias = signed_offset ? GX_ITB_STU : GX_ITB_NONE;
    GXSetTevIndirect(tev_stage, ind_stage, GX_ITF_8, bias, matrix_sel, wrap, wrap, GX_FALSE, GX_FALSE, GX_ITBA_OFF);
}

void Device::GXSetTevIndTile(GXTevStageID tev_stage, GXIndTexStageID ind_stage, u16 tilesize_s, u16 tilesize_t, u16 tilespacing_s, u16 tilespacing_t, GXIndTexFormat format, GXIndTexMtxID matrix_sel, GXIndTexBiasSel bias_sel, GXIndTexAlphaSel alpha_sel) {
    GXIndTexWrap wrap_s = GX_ITW_OFF;
    GXIndTexWrap wrap_t = GX_ITW_OFF;
    f32 offset_mtx[2][3];

    if (tilesize_s == 16) wrap_s = GX_ITW_16;
    else if (tilesize_s == 32) wrap_s = GX_ITW_32;
    else if (tilesize_s == 64) wrap_s = GX_ITW_64;
    else if (tilesize_s == 128) wrap_s = GX_ITW_128;
    else if (tilesize_s == 256) wrap_s = GX_ITW_256;

    if (tilesize_t == 16) wrap_t = GX_ITW_16;
    else if (tilesize_t == 32) wrap_t = GX_ITW_32;
    else if (tilesize_t == 64) wrap_t = GX_ITW_64;
    else if (tilesize_t == 128) wrap_t = GX_ITW_128;
    else if (tilesize_t == 256) wrap_t = GX_ITW_256;

    offset_mtx[0][0] = ((f32)tilespacing_s) / (f32)(1 << 10);
    offset_mtx[0][1] = 0.0f;
    offset_mtx[0][2] = 0.0f;
    offset_mtx[1][0] = 0.0f;
    offset_mtx[1][1] = ((f32)tilespacing_t) / (f32)(1 << 10);
    offset_mtx[1][2] = 0.0f;

    GXSetIndTexMtx(matrix_sel, offset_mtx, 10);
    GXSetTevIndirect(tev_stage, ind_stage, format, bias_sel, matrix_sel, wrap_s, wrap_t, GX_FALSE, GX_TRUE, alpha_sel);
}

void Device::GXSetTevIndBumpST(GXTevStageID tev_stage, GXIndTexStageID ind_stage, GXIndTexMtxID matrix_sel) {
    GXSetTevIndirect(tev_stage, ind_stage, GX_ITF_8, GX_ITB_ST, matrix_sel, GX_ITW_OFF, GX_ITW_OFF, GX_FALSE, GX_FALSE, GX_ITBA_OFF);
}

void Device::GXSetTevIndBumpXYZ(GXTevStageID tev_stage, GXIndTexStageID ind_stage, GXIndTexMtxID matrix_sel) {
    GXSetTevIndirect(tev_stage, ind_stage, GX_ITF_8, GX_ITB_STU, matrix_sel, GX_ITW_OFF, GX_ITW_OFF, GX_FALSE, GX_FALSE, GX_ITBA_OFF);
}

void Device::GXSetTevIndRepeat(GXTevStageID tev_stage) {
    GXSetTevIndirect(tev_stage, GX_INDTEXSTAGE0, GX_ITF_8, GX_ITB_NONE, GX_ITM_OFF, GX_ITW_OFF, GX_ITW_OFF, GX_TRUE, GX_FALSE, GX_ITBA_OFF);
}

void Device::__GXSetIndirectMask(u32 mask) { rainfall::logging::stub(); (void)mask; }

} // namespace rainfall::gx
