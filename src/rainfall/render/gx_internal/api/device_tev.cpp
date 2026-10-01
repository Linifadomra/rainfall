#include "rainfall/render/gx_internal/device.hpp"

namespace rainfall::gx {

void Device::GXSetTevOp(GXTevStageID id, GXTevMode mode) {
    if (id >= GX_MAX_TEVSTAGE) return;
    auto& stage = m_submitState.tevStages[id];
    RFTevStage prev;
    memcpy(&prev, &stage, sizeof(prev));
    stage.colorOp.op = GX_TEV_ADD;
    stage.colorOp.bias = GX_TB_ZERO;
    stage.colorOp.scale = GX_CS_SCALE_1;
    stage.colorOp.clamp = GX_TRUE;
    stage.colorOp.outReg = GX_TEVPREV;

    stage.alphaOp.op = GX_TEV_ADD;
    stage.alphaOp.bias = GX_TB_ZERO;
    stage.alphaOp.scale = GX_CS_SCALE_1;
    stage.alphaOp.clamp = GX_TRUE;
    stage.alphaOp.outReg = GX_TEVPREV;

    GXTevColorArg ca = GX_CC_ZERO, cb = GX_CC_TEXC, cc = GX_CC_RASC, cd = GX_CC_ZERO;
    GXTevAlphaArg aa = GX_CA_ZERO, ab = GX_CA_TEXA, ac = GX_CA_RASA, ad = GX_CA_ZERO;

    switch (mode) {
        case GX_MODULATE:
            ca = GX_CC_ZERO; cb = GX_CC_TEXC; cc = GX_CC_RASC; cd = GX_CC_ZERO;
            aa = GX_CA_ZERO; ab = GX_CA_TEXA; ac = GX_CA_RASA; ad = GX_CA_ZERO;
            break;
        case GX_DECAL:
        case GX_REPLACE:
            ca = GX_CC_TEXC; cb = GX_CC_ZERO; cc = GX_CC_ZERO; cd = GX_CC_ZERO;
            aa = GX_CA_TEXA; ab = GX_CA_ZERO; ac = GX_CA_ZERO; ad = GX_CA_ZERO;
            break;
        case GX_BLEND:
            ca = GX_CC_RASC; cb = GX_CC_TEXC; cc = GX_CC_TEXA; cd = GX_CC_ZERO;
            aa = GX_CA_RASA; ab = GX_CA_TEXA; ac = GX_CA_TEXA; ad = GX_CA_ZERO;
            break;
        case GX_PASSCLR:
            ca = GX_CC_RASC; cb = GX_CC_ZERO; cc = GX_CC_ZERO; cd = GX_CC_ZERO;
            aa = GX_CA_RASA; ab = GX_CA_ZERO; ac = GX_CA_ZERO; ad = GX_CA_ZERO;
            break;
        default:
            break;
    }

    stage.colorIn.a = ca; stage.colorIn.b = cb; stage.colorIn.c = cc; stage.colorIn.d = cd;
    stage.alphaIn.a = aa; stage.alphaIn.b = ab; stage.alphaIn.c = ac; stage.alphaIn.d = ad;

    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEV_COLOR_OP);
    rfGXCmdWriteU8((u8)id); rfGXCmdWriteU8((u8)GX_TEV_ADD); rfGXCmdWriteU8((u8)GX_TB_ZERO);
    rfGXCmdWriteU8((u8)GX_CS_SCALE_1); rfGXCmdWriteU8((u8)GX_TRUE); rfGXCmdWriteU8((u8)GX_TEVPREV);

    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEV_ALPHA_OP);
    rfGXCmdWriteU8((u8)id); rfGXCmdWriteU8((u8)GX_TEV_ADD); rfGXCmdWriteU8((u8)GX_TB_ZERO);
    rfGXCmdWriteU8((u8)GX_CS_SCALE_1); rfGXCmdWriteU8((u8)GX_TRUE); rfGXCmdWriteU8((u8)GX_TEVPREV);

    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEV_COLOR_IN);
    rfGXCmdWriteU8((u8)id); rfGXCmdWriteU8((u8)ca); rfGXCmdWriteU8((u8)cb); rfGXCmdWriteU8((u8)cc); rfGXCmdWriteU8((u8)cd);

    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEV_ALPHA_IN);
    rfGXCmdWriteU8((u8)id); rfGXCmdWriteU8((u8)aa); rfGXCmdWriteU8((u8)ab); rfGXCmdWriteU8((u8)ac); rfGXCmdWriteU8((u8)ad);

    if (memcmp(&prev, &stage, sizeof(RFTevStage)) != 0)
        state::setDirty(&m_submitState, RF_DIRTY_TEV);
}

void Device::GXSetTevColorIn(GXTevStageID stage, GXTevColorArg a, GXTevColorArg b, GXTevColorArg c, GXTevColorArg d) {
    if (stage < GX_MAX_TEVSTAGE) {
        rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEV_COLOR_IN);
        rfGXCmdWriteU8((u8)stage);
        rfGXCmdWriteU8((u8)a);
        rfGXCmdWriteU8((u8)b);
        rfGXCmdWriteU8((u8)c);
        rfGXCmdWriteU8((u8)d);
        RFTevColorPass& in = m_submitState.tevStages[stage].colorIn;
        if (in.a == a && in.b == b && in.c == c && in.d == d)
            return;
        in.a = a;
        in.b = b;
        in.c = c;
        in.d = d;
        state::setDirty(&m_submitState, RF_DIRTY_TEV);
    }
}

void Device::GXSetTevAlphaIn(GXTevStageID stage, GXTevAlphaArg a, GXTevAlphaArg b, GXTevAlphaArg c, GXTevAlphaArg d) {
    if (stage < GX_MAX_TEVSTAGE) {
        rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEV_ALPHA_IN);
        rfGXCmdWriteU8((u8)stage);
        rfGXCmdWriteU8((u8)a);
        rfGXCmdWriteU8((u8)b);
        rfGXCmdWriteU8((u8)c);
        rfGXCmdWriteU8((u8)d);
        RFTevAlphaPass& in = m_submitState.tevStages[stage].alphaIn;
        if (in.a == a && in.b == b && in.c == c && in.d == d)
            return;
        in.a = a;
        in.b = b;
        in.c = c;
        in.d = d;
        state::setDirty(&m_submitState, RF_DIRTY_TEV);
    }
}

void Device::GXSetTevColorOp(GXTevStageID stage, GXTevOp op, GXTevBias bias, GXTevScale scale, GXBool clamp, GXTevRegID out_reg) {
    if (stage < GX_MAX_TEVSTAGE) {
        rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEV_COLOR_OP);
        rfGXCmdWriteU8((u8)stage);
        rfGXCmdWriteU8((u8)op);
        rfGXCmdWriteU8((u8)bias);
        rfGXCmdWriteU8((u8)scale);
        rfGXCmdWriteU8((u8)clamp);
        rfGXCmdWriteU8((u8)out_reg);
        RFTevOpConfig& cfg = m_submitState.tevStages[stage].colorOp;
        if (cfg.op == op && cfg.bias == bias && cfg.scale == scale && cfg.clamp == clamp &&
            cfg.outReg == out_reg)
            return;
        cfg.op = op;
        cfg.bias = bias;
        cfg.scale = scale;
        cfg.clamp = clamp;
        cfg.outReg = out_reg;
        state::setDirty(&m_submitState, RF_DIRTY_TEV);
    }
}

void Device::GXSetTevAlphaOp(GXTevStageID stage, GXTevOp op, GXTevBias bias, GXTevScale scale, GXBool clamp, GXTevRegID out_reg) {
    if (stage < GX_MAX_TEVSTAGE) {
        rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEV_ALPHA_OP);
        rfGXCmdWriteU8((u8)stage);
        rfGXCmdWriteU8((u8)op);
        rfGXCmdWriteU8((u8)bias);
        rfGXCmdWriteU8((u8)scale);
        rfGXCmdWriteU8((u8)clamp);
        rfGXCmdWriteU8((u8)out_reg);
        RFTevOpConfig& cfg = m_submitState.tevStages[stage].alphaOp;
        if (cfg.op == op && cfg.bias == bias && cfg.scale == scale && cfg.clamp == clamp &&
            cfg.outReg == out_reg)
            return;
        cfg.op = op;
        cfg.bias = bias;
        cfg.scale = scale;
        cfg.clamp = clamp;
        cfg.outReg = out_reg;
        state::setDirty(&m_submitState, RF_DIRTY_TEV);
    }
}

void Device::GXSetTevColor(GXTevRegID id, GXColor color) {
    if (id < GX_MAX_TEVREG) {
        rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEV_COLOR);
        rfGXCmdWriteU8((u8)id);
        rfGXCmdWriteData(&color, sizeof(color));
        GXColorS10& reg = m_submitState.tevRegs[id];
        if (reg.r == color.r && reg.g == color.g && reg.b == color.b && reg.a == color.a)
            return;
        reg.r = color.r;
        reg.g = color.g;
        reg.b = color.b;
        reg.a = color.a;
        state::setDirty(&m_submitState, RF_DIRTY_TEVREG);
    }
}

void Device::GXSetTevColorS10(GXTevRegID id, GXColorS10 color) {
    if (id < GX_MAX_TEVREG) {
        rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEV_COLOR_S10);
        rfGXCmdWriteU8((u8)id);
        rfGXCmdWriteData(&color, sizeof(color));
        GXColorS10& reg = m_submitState.tevRegs[id];
        if (reg.r == color.r && reg.g == color.g && reg.b == color.b && reg.a == color.a)
            return;
        reg.r = color.r;
        reg.g = color.g;
        reg.b = color.b;
        reg.a = color.a;
        state::setDirty(&m_submitState, RF_DIRTY_TEVREG);
    }
}

void Device::GXSetTevKColor(GXTevKColorID id, GXColor color) {
    if (id < GX_MAX_KCOLOR) {
        rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEV_KCOLOR);
        rfGXCmdWriteU8((u8)id);
        rfGXCmdWriteData(&color, sizeof(color));
        GXColor& reg = m_submitState.tevKColors[id];
        if (reg.r == color.r && reg.g == color.g && reg.b == color.b && reg.a == color.a)
            return;
        reg = color;
        state::setDirty(&m_submitState, RF_DIRTY_TEVREG);
    }
}

void Device::GXSetTevKColorSel(GXTevStageID stage, GXTevKColorSel sel) {
    if (stage < GX_MAX_TEVSTAGE) {
        rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEV_KCOLOR_SEL);
        rfGXCmdWriteU8((u8)stage);
        rfGXCmdWriteU8((u8)sel);
        if (m_submitState.tevStages[stage].kcSel == sel)
            return;
        m_submitState.tevStages[stage].kcSel = sel;
        state::setDirty(&m_submitState, RF_DIRTY_TEV);
    }
}

void Device::GXSetTevKAlphaSel(GXTevStageID stage, GXTevKAlphaSel sel) {
    if (stage < GX_MAX_TEVSTAGE) {
        rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEV_KALPHA_SEL);
        rfGXCmdWriteU8((u8)stage);
        rfGXCmdWriteU8((u8)sel);
        if (m_submitState.tevStages[stage].kaSel == sel)
            return;
        m_submitState.tevStages[stage].kaSel = sel;
        state::setDirty(&m_submitState, RF_DIRTY_TEV);
    }
}

void Device::GXSetTevSwapMode(GXTevStageID stage, GXTevSwapSel ras_sel, GXTevSwapSel tex_sel) {
    if (stage < GX_MAX_TEVSTAGE) {
        ras_sel = (GXTevSwapSel)((u8)ras_sel & 0x3);
        tex_sel = (GXTevSwapSel)((u8)tex_sel & 0x3);
        rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEV_SWAP_MODE);
        rfGXCmdWriteU8((u8)stage);
        rfGXCmdWriteU8((u8)ras_sel);
        rfGXCmdWriteU8((u8)tex_sel);
        if (m_submitState.tevStages[stage].rasSwap == ras_sel &&
            m_submitState.tevStages[stage].texSwap == tex_sel)
            return;
        m_submitState.tevStages[stage].rasSwap = ras_sel;
        m_submitState.tevStages[stage].texSwap = tex_sel;
        state::setDirty(&m_submitState, RF_DIRTY_TEV);
    }
}

void Device::GXSetTevSwapModeTable(GXTevSwapSel table, GXTevColorChan red, GXTevColorChan green, GXTevColorChan blue, GXTevColorChan alpha) {
    if (table < GX_MAX_TEVSWAP) {
        rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEV_SWAP_MODE_TABLE);
        rfGXCmdWriteU8((u8)table);
        rfGXCmdWriteU8((u8)red);
        rfGXCmdWriteU8((u8)green);
        rfGXCmdWriteU8((u8)blue);
        rfGXCmdWriteU8((u8)alpha);
        RFTevSwap& swap = m_submitState.tevSwapTable[table];
        if (swap.red == red && swap.green == green && swap.blue == blue && swap.alpha == alpha)
            return;
        swap.red = red;
        swap.green = green;
        swap.blue = blue;
        swap.alpha = alpha;
        state::setDirty(&m_submitState, RF_DIRTY_TEV);
    }
}

void Device::GXSetTevClampMode(void) {}  // stub

void Device::GXSetTevOrder(GXTevStageID stage, GXTexCoordID coord, GXTexMapID map, GXChannelID color) {
    if (stage < GX_MAX_TEVSTAGE) {
        rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEV_ORDER);
        rfGXCmdWriteU8((u8)stage);
        rfGXCmdWriteU8((u8)coord);
        rfGXCmdWriteU8((u8)map);
        rfGXCmdWriteU8((u8)color);
        if (m_submitState.tevStages[stage].texCoordId == coord &&
            m_submitState.tevStages[stage].texMapId == map &&
            m_submitState.tevStages[stage].channelId == color)
            return;
        m_submitState.tevStages[stage].texCoordId = coord;
        m_submitState.tevStages[stage].texMapId = map;
        m_submitState.tevStages[stage].channelId = color;
        state::setDirty(&m_submitState, RF_DIRTY_TEV);
    }
}

void Device::GXSetNumTevStages(u8 nStages) {
    if (nStages <= GX_MAX_TEVSTAGE) {
        rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_NUM_TEV_STAGES);
        rfGXCmdWriteU8(nStages);
        if (m_submitState.numTevStages == nStages)
            return;
        m_submitState.numTevStages = nStages;
        state::setDirty(&m_submitState, RF_DIRTY_TEV);
    }
}

void Device::GXSetAlphaCompare(GXCompare comp0, u8 ref0, GXAlphaOp op, GXCompare comp1, u8 ref1) {
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_ALPHA_COMPARE);
    rfGXCmdWriteU8((u8)comp0);
    rfGXCmdWriteU8(ref0);
    rfGXCmdWriteU8((u8)op);
    rfGXCmdWriteU8((u8)comp1);
    rfGXCmdWriteU8(ref1);
    const RFAlphaCompareState& ac = m_submitState.alphaCompare;
    if (ac.comp0 == comp0 && ac.ref0 == ref0 && ac.op == op && ac.comp1 == comp1 && ac.ref1 == ref1)
        return;
    m_submitState.alphaCompare.comp0 = comp0;
    m_submitState.alphaCompare.ref0 = ref0;
    m_submitState.alphaCompare.op = op;
    m_submitState.alphaCompare.comp1 = comp1;
    m_submitState.alphaCompare.ref1 = ref1;
    state::setDirty(&m_submitState, RF_DIRTY_ALPHA);
}

void Device::GXSetZTexture(GXZTexOp op, GXTexFmt fmt, u32 bias) {
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_ZTEXTURE);
    rfGXCmdWriteU8((u8)op);
    rfGXCmdWriteU8((u8)fmt);
    rfGXCmdWriteU32(bias);
    m_submitState.zTexture.op = op;
    m_submitState.zTexture.fmt = fmt;
    m_submitState.zTexture.bias = bias;
    state::setDirty(&m_submitState, RF_DIRTY_ZTEX);
}

void Device::GXSetNumIndStages(u8 nIndStages) {
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_NUM_IND_STAGES);
    rfGXCmdWriteU8(nIndStages);
    if (m_submitState.numIndStages == nIndStages)
        return;
    m_submitState.numIndStages = nIndStages;
    state::setDirty(&m_submitState, RF_DIRTY_INDIRECT);
}

void Device::GXSetIndTexOrder(GXIndTexStageID ind_stage, GXTexCoordID tex_coord, GXTexMapID tex_map) {
    if (ind_stage >= GX_MAX_INDTEXSTAGE) return;
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_IND_TEX_ORDER);
    rfGXCmdWriteU8((u8)ind_stage);
    rfGXCmdWriteU8((u8)tex_coord);
    rfGXCmdWriteU8((u8)tex_map);
    m_submitState.indStages[ind_stage].texCoordId = tex_coord;
    m_submitState.indStages[ind_stage].texMapId = tex_map;
    state::setDirty(&m_submitState, RF_DIRTY_INDIRECT);
}

void Device::GXSetIndTexCoordScale(GXIndTexStageID ind_stage, GXIndTexScale scale_s, GXIndTexScale scale_t) {
    if (ind_stage >= GX_MAX_INDTEXSTAGE) return;
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_IND_TEX_COORD_SCALE);
    rfGXCmdWriteU8((u8)ind_stage);
    rfGXCmdWriteU8((u8)scale_s);
    rfGXCmdWriteU8((u8)scale_t);
    m_submitState.indStages[ind_stage].scaleS = scale_s;
    m_submitState.indStages[ind_stage].scaleT = scale_t;
    state::setDirty(&m_submitState, RF_DIRTY_INDIRECT);
}

void Device::GXSetIndTexMtx(GXIndTexMtxID mtx_id, f32 offset[2][3], s8 scale_exp) {
    if (mtx_id < GX_ITM_0 || mtx_id > GX_ITM_2) return;
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_IND_TEX_MTX);
    rfGXCmdWriteU8((u8)mtx_id);
    rfGXCmdWriteData(offset, sizeof(f32) * 6);
    rfGXCmdWriteS8(scale_exp);
    u32 idx = (u32)(mtx_id - GX_ITM_0);
    memcpy(m_submitState.indTexMtx[idx].mtx, offset, sizeof(f32) * 6);
    m_submitState.indTexMtx[idx].scaleExp = (s8)((((s32)scale_exp + 17) & 0x1F) - 17);
    state::setDirty(&m_submitState, RF_DIRTY_INDIRECT);
}

void Device::GXSetTevDirect(GXTevStageID tev_stage) {
    if (tev_stage >= GX_MAX_TEVSTAGE) return;
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEV_DIRECT);
    rfGXCmdWriteU8((u8)tev_stage);
    RFTevStage prev;
    memcpy(&prev, &m_submitState.tevStages[tev_stage], sizeof(prev));
    m_submitState.tevStages[tev_stage].indTexStage = GX_INDTEXSTAGE0;
    m_submitState.tevStages[tev_stage].indTexFormat = GX_ITF_8;
    m_submitState.tevStages[tev_stage].indTexBiasSel = GX_ITB_NONE;
    m_submitState.tevStages[tev_stage].indTexAlphaSel = GX_ITBA_OFF;
    m_submitState.tevStages[tev_stage].indTexMtxId = GX_ITM_OFF;
    m_submitState.tevStages[tev_stage].indTexWrapS = GX_ITW_OFF;
    m_submitState.tevStages[tev_stage].indTexWrapT = GX_ITW_OFF;
    m_submitState.tevStages[tev_stage].indTexAddPrev = GX_FALSE;
    m_submitState.tevStages[tev_stage].indTexUseOrigLOD = GX_FALSE;
    if (memcmp(&prev, &m_submitState.tevStages[tev_stage], sizeof(RFTevStage)) != 0)
        state::setDirty(&m_submitState, RF_DIRTY_TEV | RF_DIRTY_INDIRECT);
}

void Device::GXSetTevIndirect(GXTevStageID tev_stage, GXIndTexStageID ind_stage, GXIndTexFormat format, GXIndTexBiasSel bias_sel, GXIndTexMtxID matrix_sel, GXIndTexWrap wrap_s, GXIndTexWrap wrap_t, GXBool add_prev, GXBool utc_lod, GXIndTexAlphaSel alpha_sel) {
    if (tev_stage >= GX_MAX_TEVSTAGE) return;
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEV_INDIRECT);
    rfGXCmdWriteU8((u8)tev_stage);
    rfGXCmdWriteU8((u8)ind_stage);
    rfGXCmdWriteU8((u8)format);
    rfGXCmdWriteU8((u8)bias_sel);
    rfGXCmdWriteU8((u8)matrix_sel);
    rfGXCmdWriteU8((u8)wrap_s);
    rfGXCmdWriteU8((u8)wrap_t);
    rfGXCmdWriteU8((u8)add_prev);
    rfGXCmdWriteU8((u8)utc_lod);
    rfGXCmdWriteU8((u8)alpha_sel);
    RFTevStage prev;
    memcpy(&prev, &m_submitState.tevStages[tev_stage], sizeof(prev));
    m_submitState.tevStages[tev_stage].indTexStage = ind_stage;
    m_submitState.tevStages[tev_stage].indTexFormat = format;
    m_submitState.tevStages[tev_stage].indTexBiasSel = bias_sel;
    m_submitState.tevStages[tev_stage].indTexMtxId = matrix_sel;
    m_submitState.tevStages[tev_stage].indTexWrapS = wrap_s;
    m_submitState.tevStages[tev_stage].indTexWrapT = wrap_t;
    m_submitState.tevStages[tev_stage].indTexAddPrev = add_prev;
    m_submitState.tevStages[tev_stage].indTexUseOrigLOD = utc_lod;
    m_submitState.tevStages[tev_stage].indTexAlphaSel = alpha_sel;
    if (memcmp(&prev, &m_submitState.tevStages[tev_stage], sizeof(RFTevStage)) != 0)
        state::setDirty(&m_submitState, RF_DIRTY_INDIRECT);
}

void Device::GXSetTevIndWarp(GXTevStageID tev_stage, GXIndTexStageID ind_stage, u8 signed_offset, u8 replace_mode, GXIndTexMtxID matrix_sel) {
    GXIndTexWrap wrap = replace_mode ? GX_ITW_0 : GX_ITW_OFF;
    GXIndTexBiasSel bias = signed_offset ? GX_ITB_STU : GX_ITB_NONE;
    GXSetTevIndirect(tev_stage, ind_stage, GX_ITF_8, bias, matrix_sel, wrap, wrap, GX_FALSE, GX_FALSE, GX_ITBA_OFF);
}

static inline GXIndTexWrap rfTileSizeToWrap(u16 tilesize) {
    switch (tilesize) {
        case 16:  return GX_ITW_16;
        case 32:  return GX_ITW_32;
        case 64:  return GX_ITW_64;
        case 128: return GX_ITW_128;
        case 256: return GX_ITW_256;
        default:  return GX_ITW_OFF;
    }
}

void Device::GXSetTevIndTile(GXTevStageID tev_stage, GXIndTexStageID ind_stage, u16 tilesize_s, u16 tilesize_t, u16 tilespacing_s, u16 tilespacing_t, GXIndTexFormat format, GXIndTexMtxID matrix_sel, GXIndTexBiasSel bias_sel, GXIndTexAlphaSel alpha_sel) {
    GXIndTexWrap wrap_s = rfTileSizeToWrap(tilesize_s);
    GXIndTexWrap wrap_t = rfTileSizeToWrap(tilesize_t);

    f32 offset_mtx[2][3] = {
        { (f32)tilespacing_s * (1.0f / 1024.0f), 0.0f, 0.0f },
        { 0.0f, (f32)tilespacing_t * (1.0f / 1024.0f), 0.0f }
    };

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

void Device::__GXSetIndirectMask(u32 mask) { (void)mask; }  // stub

} // namespace rainfall::gx
