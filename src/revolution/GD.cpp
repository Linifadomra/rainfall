#include "revolution/gd.h"
#include "revolution/gx.h"
#include "revolution/os.h"
#include <cstring>

namespace rainfall::gx {
u32 registerDisplayListTexture(const void* data);
} // namespace rainfall::gx


extern "C" {

void GDSetTexCoordGen(GXTexCoordID dst_coord, GXTexGenType func, GXTexGenSrc src_param, GXBool normalize, u32 postmtx) {
    u32 form;
    u32 tgType;
    u32 proj;
    u32 row;
    u32 embossRow;
    u32 embossLit;

    form = XF_TEX_AB11;
    proj = XF_TEX_ST;
    row = XF_TEX0_INROW;
    embossRow = XF_TEX0_INROW;
    embossLit = 0;

    switch (src_param) {
    case GX_TG_POS:
        row = XF_GEOM_INROW;
        form = XF_TEX_ABC1;
        break;
    case GX_TG_NRM:
        row = XF_NORMAL_INROW;
        form = XF_TEX_ABC1;
        break;
    case GX_TG_BINRM:
        row = XF_BINORMAL_T_INROW;
        form = XF_TEX_ABC1;
        break;
    case GX_TG_TANGENT:
        row = XF_BINORMAL_B_INROW;
        form = XF_TEX_ABC1;
        break;
    case GX_TG_COLOR0:
        row = XF_COLORS_INROW;
        break;
    case GX_TG_COLOR1:
        row = XF_COLORS_INROW;
        break;
    case GX_TG_TEX0:
        row = XF_TEX0_INROW;
        break;
    case GX_TG_TEX1:
        row = XF_TEX1_INROW;
        break;
    case GX_TG_TEX2:
        row = XF_TEX2_INROW;
        break;
    case GX_TG_TEX3:
        row = XF_TEX3_INROW;
        break;
    case GX_TG_TEX4:
        row = XF_TEX4_INROW;
        break;
    case GX_TG_TEX5:
        row = XF_TEX5_INROW;
        break;
    case GX_TG_TEX6:
        row = XF_TEX6_INROW;
        break;
    case GX_TG_TEX7:
        row = XF_TEX7_INROW;
        break;
    case GX_TG_TEXCOORD0:
        embossRow = 0;
        break;
    case GX_TG_TEXCOORD1:
        embossRow = 1;
        break;
    case GX_TG_TEXCOORD2:
        embossRow = 2;
        break;
    case GX_TG_TEXCOORD3:
        embossRow = 3;
        break;
    case GX_TG_TEXCOORD4:
        embossRow = 4;
        break;
    case GX_TG_TEXCOORD5:
        embossRow = 5;
        break;
    case GX_TG_TEXCOORD6:
        embossRow = 6;
        break;
    default:
        break;
    }

    switch (func) {
    case GX_TG_MTX2x4:
        tgType = XF_TEXGEN_REGULAR;
        break;

    case GX_TG_MTX3x4:
        tgType = XF_TEXGEN_REGULAR;
        proj = XF_TEX_STQ;
        break;

    case GX_TG_BUMP0:
    case GX_TG_BUMP1:
    case GX_TG_BUMP2:
    case GX_TG_BUMP3:
    case GX_TG_BUMP4:
    case GX_TG_BUMP5:
    case GX_TG_BUMP6:
    case GX_TG_BUMP7:
        tgType = XF_TEXGEN_EMBOSS_MAP;
        embossLit = (u32)(func - GX_TG_BUMP0);
        break;

    case GX_TG_SRTG:
        if (src_param == GX_TG_COLOR0) {
            tgType = XF_TEXGEN_COLOR_STRGBC0;
        } else {
            tgType = XF_TEXGEN_COLOR_STRGBC1;
        }
        break;

    default:
        break;
    }

    GDWriteXFCmd((u16)(XF_TEX0_ID + dst_coord), XF_TEX(proj, form, tgType, row, embossRow, embossLit));
    GDWriteXFCmd((u16)(XF_DUALTEX0_ID + dst_coord), XF_DUALTEX((postmtx - GX_PTTEXMTX0), normalize));
}

#define GEN_MODE_MASK_SETCULLMODE (0x000003 << GEN_MODE_REJECT_EN_SHIFT)

void GDSetCullMode(GXCullMode mode) {
    static u8 cm2hw[] = {0, 2, 1, 3};
    GDWriteBPCmd(SS_MASK(GEN_MODE_MASK_SETCULLMODE));
    GDWriteBPCmd(GEN_MODE(0, 0, 0, 0, cm2hw[mode], 0, 0, GEN_MODE_ID));
}

#define GEN_MODE_MASK_SETGENMODE ((0x00000F << GEN_MODE_NTEX_SHIFT) | (0x000003 << GEN_MODE_NCOL_SHIFT) | (0x00000F << GEN_MODE_NTEV_SHIFT))

void GDSetGenMode(u8 nTexGens, u8 nChans, u8 nTevs) {
    GDWriteBPCmd(SS_MASK(GEN_MODE_MASK_SETGENMODE));
    GDWriteBPCmd(GEN_MODE(nTexGens, nChans, 0, (nTevs - 1), 0, 0, 0, GEN_MODE_ID));
    GDWriteXFCmd(XF_NUMCOLORS_ID, XF_NUMCOLORS(nChans));
    GDWriteXFCmd(XF_NUMTEX_ID, XF_NUMTEX(nTexGens));
}

#define GEN_MODE_MASK_SETGENMODE2                                                                                                                    \
    ((0x00000F << GEN_MODE_NTEX_SHIFT) | (0x000003 << GEN_MODE_NCOL_SHIFT) | (0x00000F << GEN_MODE_NTEV_SHIFT) |                                     \
     (0x000003 << GEN_MODE_REJECT_EN_SHIFT) | (0x000007 << GEN_MODE_NBMP_SHIFT))

void GDSetGenMode2(u8 nTexGens, u8 nChans, u8 nTevs, u8 nInds, GXCullMode cm) {
    static u8 cm2hw[] = {0, 2, 1, 3};
    GDWriteBPCmd(SS_MASK(GEN_MODE_MASK_SETGENMODE2));
    GDWriteBPCmd(GEN_MODE(nTexGens, nChans, 0, (nTevs - 1), cm2hw[cm], nInds, 0, GEN_MODE_ID));
    GDWriteXFCmd(XF_NUMCOLORS_ID, XF_NUMCOLORS(nChans));
    GDWriteXFCmd(XF_NUMTEX_ID, XF_NUMTEX(nTexGens));
}

void GDSetTevIndirect(GXTevStageID tev_stage, GXIndTexStageID ind_stage, GXIndTexFormat format, GXIndTexBiasSel bias_sel, GXIndTexMtxID matrix_sel,
                      GXIndTexWrap wrap_s, GXIndTexWrap wrap_t, GXBool add_prev, GXBool utc_lod, GXIndTexAlphaSel alpha_sel) {
    GDWriteBPCmd(IND_CMD((ind_stage & 3), (format & 3), (bias_sel & 7), (alpha_sel & 3), (matrix_sel & 0x0F), (wrap_s & 7), (wrap_t & 7),
                         (utc_lod & 1), (add_prev & 1), (IND_CMD0_ID + (tev_stage & 0x0F))));
}

void GDSetTevDirect(GXTevStageID tev_stage) {
    GDSetTevIndirect(tev_stage, GX_INDTEXSTAGE0, GX_ITF_8, GX_ITB_NONE, GX_ITM_OFF, GX_ITW_OFF, GX_ITW_OFF, GX_FALSE, GX_FALSE, GX_ITBA_OFF);
}

void GDSetChanAmbColor(GXChannelID chan, GXColor color) {
    GDWriteXFCmd((u16)(XF_AMBIENT0_ID + (chan & 1)), (((u32)color.r << 24) | ((u32)color.g << 16) | ((u32)color.b << 8) | ((u32)color.a)));
}

void GDSetChanMatColor(GXChannelID chan, GXColor color) {
    GDWriteXFCmd((u16)(XF_MATERIAL0_ID + (chan & 1)), (((u32)color.r << 24) | ((u32)color.g << 16) | ((u32)color.b << 8) | ((u32)color.a)));
}

void GDSetChanCtrl(GXChannelID chan, GXBool enable, GXColorSrc amb_src, GXColorSrc mat_src, u32 light_mask, GXDiffuseFn diff_fn, GXAttnFn attn_fn) {
    u32 reg = XF_COLOR0CNTRL_F_PS(mat_src, enable, (light_mask & 0x0f), amb_src, ((attn_fn == GX_AF_SPEC) ? GX_DF_NONE : diff_fn),
                                  (attn_fn != GX_AF_NONE), (attn_fn != GX_AF_SPEC), ((light_mask >> 4) & 0x0f));
    GDWriteXFCmd((u16)(XF_COLOR0CNTRL_ID + (chan & 3)), reg);

    if (chan == GX_COLOR0A0 || chan == GX_COLOR1A1) {
        GDWriteXFCmd((u16)(XF_COLOR0CNTRL_ID + (chan - 2)), reg);
    }
}

void GDSetFog(GXFogType type, f32 startz, f32 endz, f32 nearz, f32 farz, GXColor color) {
    f32 A, B, B_mant, C, A_f;
    u32 b_expn, b_m, a_hex, c_hex;
    u32 fsel, proj;

    fsel = (u32)(type & 0x07);
    proj = (u32)((type >> 3) & 0x01);

    if (proj) {
        if ((farz == nearz) || (endz == startz)) {
            A_f = 0.0f;
            C = 0.0f;
        } else {
            A = 1.0f / (endz - startz);
            A_f = (farz - nearz) * A;
            C = (startz - nearz) * A;
        }

        b_expn = 0;
        b_m = 0;
    } else {
        if ((farz == nearz) || (endz == startz)) {
            A = 0.0f;
            B = 0.5f;
            C = 0.0f;
        } else {
            A = (farz * nearz) / ((farz - nearz) * (endz - startz));
            B = farz / (farz - nearz);
            C = startz / (endz - startz);
        }

        B_mant = B;
        b_expn = 1;
        while (B_mant > 1.0f) {
            B_mant /= 2.0f;
            b_expn++;
        }
        while ((B_mant > 0.0f) && (B_mant < 0.5f)) {
            B_mant *= 2.0f;
            b_expn--;
        }

        A_f = A / (1 << (b_expn));
        b_m = (u32)(B_mant * 8388638.0f);
    }

    a_hex = (*(u32*)&A_f);
    c_hex = (*(u32*)&C);

    GDWriteBPCmd(TEV_FOG_PARAM_0_PS((a_hex >> 12), TEV_FOG_PARAM_0_ID));
    GDWriteBPCmd(TEV_FOG_PARAM_1(b_m, TEV_FOG_PARAM_1_ID));
    GDWriteBPCmd(TEV_FOG_PARAM_2(b_expn, TEV_FOG_PARAM_2_ID));
    GDWriteBPCmd(TEV_FOG_PARAM_3_PS((c_hex >> 12), proj, fsel, TEV_FOG_PARAM_3_ID));
    GDWriteBPCmd(TEV_FOG_COLOR(color.b, color.g, color.r, TEV_FOG_COLOR_ID));
}

void GDSetBlendMode(GXBlendMode type, GXBlendFactor src_factor, GXBlendFactor dst_factor, GXLogicOp logic_op) {
    GDWriteBPCmd(SS_MASK(PE_CMODE1_MASK_SETBLENDMODE));

    GDWriteBPCmd(PE_CMODE0(((type == GX_BM_BLEND) || (type == GX_BM_SUBTRACT)), (type == GX_BM_LOGIC), 0, 0, 0, dst_factor, src_factor,
                           (type == GX_BM_SUBTRACT), logic_op, PE_CMODE0_ID));
}

void GDSetBlendModeEtc(GXBlendMode type, GXBlendFactor src_factor, GXBlendFactor dst_factor, GXLogicOp logic_op, GXBool color_update_enable,
                       GXBool alpha_update_enable, GXBool dither_enable) {
    GDWriteBPCmd(PE_CMODE0(((type == GX_BM_BLEND) || (type == GX_BM_SUBTRACT)), (type == GX_BM_LOGIC), dither_enable, color_update_enable,
                           alpha_update_enable, dst_factor, src_factor, (type == GX_BM_SUBTRACT), logic_op, PE_CMODE0_ID));
}

void GDSetZMode(GXBool compare_enable, GXCompare func, GXBool update_enable) {
    GDWriteBPCmd(PE_ZMODE(compare_enable, func, update_enable, PE_ZMODE_ID));
}

void GDSetDstAlpha(GXBool enable, u8 alpha) {
    GDWriteBPCmd(PE_CMODE1(alpha, enable, PE_CMODE1_ID));
}

void GDSetTevColorCalc(GXTevStageID stage, GXTevColorArg a, GXTevColorArg b, GXTevColorArg c, GXTevColorArg d, GXTevOp op, GXTevBias bias,
                       GXTevScale scale, GXBool clamp, GXTevRegID out_reg) {
    if (op <= GX_TEV_SUB) {
        GDWriteBPCmd(TEV_COLOR_ENV(d, c, b, a, bias, (op & 1), clamp, scale, out_reg, TEV_COLOR_ENV_0_ID + 2 * (u32)stage));
    } else {
        GDWriteBPCmd(TEV_COLOR_ENV(d, c, b, a, GX_MAX_TEVBIAS, (op & 1), clamp, ((op >> 1) & 3), out_reg, TEV_COLOR_ENV_0_ID + 2 * (u32)stage));
    }
}

void GDSetTevAlphaCalcAndSwap(GXTevStageID stage, GXTevAlphaArg a, GXTevAlphaArg b, GXTevAlphaArg c, GXTevAlphaArg d, GXTevOp op, GXTevBias bias,
                              GXTevScale scale, GXBool clamp, GXTevRegID out_reg, GXTevSwapSel ras_sel, GXTevSwapSel tex_sel) {
    if (op <= GX_TEV_SUB) {
        GDWriteBPCmd(TEV_ALPHA_ENV(ras_sel, tex_sel, d, c, b, a, bias, (op & 1), clamp, scale, out_reg, TEV_ALPHA_ENV_0_ID + 2 * (u32)stage));
    } else {
        GDWriteBPCmd(TEV_ALPHA_ENV(ras_sel, tex_sel, d, c, b, a, GX_MAX_TEVBIAS, (op & 1), clamp, ((op >> 1) & 3), out_reg,
                                   TEV_ALPHA_ENV_0_ID + 2 * (u32)stage));
    }
}

void GDSetTevColor(GXTevRegID reg, GXColor color) {
    u32 regRA, regBG;

    regRA = TEV_REGISTERL(color.r, color.a, TEV_COLOR_REG, TEV_REGISTERL_0_ID + reg * 2);
    regBG = TEV_REGISTERH(color.b, color.g, TEV_COLOR_REG, TEV_REGISTERH_0_ID + reg * 2);
    GDWriteBPCmd(regRA);
    GDWriteBPCmd(regBG);
    GDWriteBPCmd(regBG);
    GDWriteBPCmd(regBG);
}

void GDSetAlphaCompare(GXCompare comp0, u8 ref0, GXAlphaOp op, GXCompare comp1, u8 ref1) {
    GDWriteBPCmd(TEV_ALPHAFUNC(ref0, ref1, comp0, comp1, op, TEV_ALPHAFUNC_ID));
}

void GDSetTevOrder(GXTevStageID evenStage, GXTexCoordID coord0, GXTexMapID map0, GXChannelID color0, GXTexCoordID coord1, GXTexMapID map1,
                   GXChannelID color1) {
    static u8 c2r[] = {RAS1_CC_0,  RAS1_CC_1, RAS1_CC_0, RAS1_CC_1, RAS1_CC_0, RAS1_CC_1, RAS1_CC_Z, RAS1_CC_B,
                       RAS1_CC_BN, 0,         0,         0,         0,         0,         0,         RAS1_CC_Z};

    GDWriteBPCmd(RAS1_TREF((map0 & 7), (coord0 & 7), ((map0 != GX_TEXMAP_NULL) && !(map0 & GX_TEX_DISABLE)), c2r[color0 & 0xF], (map1 & 7),
                           (coord1 & 7), ((map1 != GX_TEXMAP_NULL) && !(map1 & GX_TEX_DISABLE)), c2r[color1 & 0xF],
                           (RAS1_TREF0_ID + (evenStage / 2))));
}

static u8 GDTexMode0Ids[8] = {
    TX_SETMODE0_I0_ID, TX_SETMODE0_I1_ID, TX_SETMODE0_I2_ID, TX_SETMODE0_I3_ID,
    TX_SETMODE0_I4_ID, TX_SETMODE0_I5_ID, TX_SETMODE0_I6_ID, TX_SETMODE0_I7_ID,
};

static u8 GDTexMode1Ids[8] = {
    TX_SETMODE1_I0_ID, TX_SETMODE1_I1_ID, TX_SETMODE1_I2_ID, TX_SETMODE1_I3_ID,
    TX_SETMODE1_I4_ID, TX_SETMODE1_I5_ID, TX_SETMODE1_I6_ID, TX_SETMODE1_I7_ID,
};

static u8 GDTexImage0Ids[8] = {
    TX_SETIMAGE0_I0_ID, TX_SETIMAGE0_I1_ID, TX_SETIMAGE0_I2_ID, TX_SETIMAGE0_I3_ID,
    TX_SETIMAGE0_I4_ID, TX_SETIMAGE0_I5_ID, TX_SETIMAGE0_I6_ID, TX_SETIMAGE0_I7_ID,
};

static u8 GDTexImage3Ids[8] = {
    TX_SETIMAGE3_I0_ID, TX_SETIMAGE3_I1_ID, TX_SETIMAGE3_I2_ID, TX_SETIMAGE3_I3_ID,
    TX_SETIMAGE3_I4_ID, TX_SETIMAGE3_I5_ID, TX_SETIMAGE3_I6_ID, TX_SETIMAGE3_I7_ID,
};

static u8 GD2HWFiltConv[] = {0, 4, 1, 5, 2, 6};

void GDSetTexLookupMode(GXTexMapID id, GXTexWrapMode wrap_s, GXTexWrapMode wrap_t, GXTexFilter min_filt, GXTexFilter mag_filt, f32 min_lod,
                        f32 max_lod, f32 lod_bias, GXBool bias_clamp, GXBool do_edge_lod, GXAnisotropy max_aniso) {
    GDWriteBPCmd(TX_SETMODE0(wrap_s, wrap_t, (mag_filt == GX_LINEAR), GD2HWFiltConv[min_filt], !do_edge_lod, (u8)((s8)(lod_bias * 32.0f)), max_aniso,
                             bias_clamp, GDTexMode0Ids[id]));
    GDWriteBPCmd(TX_SETMODE1((u8)(min_lod * 16.0f), (u8)(max_lod * 16.0f), GDTexMode1Ids[id]));
}

void GDSetTexImgAttr(GXTexMapID id, u16 width, u16 height, GXTexFmt format) {
    GDWriteBPCmd(TX_SETIMAGE0(width - 1, height - 1, format, GDTexImage0Ids[id]));
}

void GDSetTexImgPtr(GXTexMapID id, void* image_ptr) {
    GDWriteBPCmd(TX_SETIMAGE3(rainfall::gx::registerDisplayListTexture(image_ptr), GDTexImage3Ids[id]));
}

void GDSetCurrentMtx(u32 pn, u32 t0, u32 t1, u32 t2, u32 t3, u32 t4, u32 t5, u32 t6, u32 t7) {
    u32 regA;
    u32 regB;

    regA = MATIDX_REG_A(pn, t0, t1, t2, t3);
    regB = MATIDX_REG_B(t4, t5, t6, t7);

    GDWriteCPCmd(CP_MATINDEX_A, regA);
    GDWriteCPCmd(CP_MATINDEX_B, regB);
    GDWriteXFCmdHdr(XF_MATINDEX_A, 2);
    GDWrite_u32(regA);
    GDWrite_u32(regB);
}

}
