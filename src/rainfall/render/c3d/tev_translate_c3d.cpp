
#include "tev_translate_c3d.h"

#include "rainfall/render/gx_internal/shader.h"
#include "dolphin/gx/GXEnum.h"

#include <string.h>
#include <unordered_map>

namespace {

struct RArg {
    u8 src;
    u8 op;
    bool isZero;
    bool isOne;
    RFC3DConstDesc cd;
};

struct ChanFold {
    u8 func;
    u8 src[3];
    u8 op[3];
    u8 scale;
    RFC3DConstDesc cd[3];
    bool dSplit;
    u8 dsFunc;
    u8 dsBiasApprox;
    RArg dsA;
    RArg dsB;
    RArg dsC;
    RArg dsD;
};

enum RegMapKind {
    REGMAP_CONST = 0,
    REGMAP_BUFFER,
};

struct TranslateCtx {
    const RFShaderConfig* cfg;
    u32 flags;
    u8 unitForTexMap[8];
    u8 regMap[3];
    u8 bufferRegIdx;
    bool bufferElected;
    bool regSwapPlanned;
    bool swapAborted;
    bool swapColorEligible;
    bool swapAlphaEligible;
    bool swapColorActive;
    bool swapAlphaActive;
    u8 swapRegIdx;
    int swapWriterStage;
    int swapReaderStage;
    int swapSetupStage;
    int swapSetupEmitIdx;
};

static bool constDescEqual(const RFC3DConstDesc& a, const RFC3DConstDesc& b) {
    return a.kind == b.kind && a.sel == b.sel;
}

static bool isAlphaOperand(u8 op) {
    return op == RF_C3D_OPD_SRC_ALPHA || op == RF_C3D_OPD_OM_SRC_ALPHA;
}

static u8 oneMinus(u8 op) {
    switch (op) {
        case RF_C3D_OPD_SRC_COLOR:    return RF_C3D_OPD_OM_SRC_COLOR;
        case RF_C3D_OPD_OM_SRC_COLOR: return RF_C3D_OPD_SRC_COLOR;
        case RF_C3D_OPD_SRC_ALPHA:    return RF_C3D_OPD_OM_SRC_ALPHA;
        case RF_C3D_OPD_OM_SRC_ALPHA: return RF_C3D_OPD_SRC_ALPHA;
        case RF_C3D_OPD_SRC_R:        return RF_C3D_OPD_OM_SRC_R;
        case RF_C3D_OPD_OM_SRC_R:     return RF_C3D_OPD_SRC_R;
        case RF_C3D_OPD_SRC_G:        return RF_C3D_OPD_OM_SRC_G;
        case RF_C3D_OPD_OM_SRC_G:     return RF_C3D_OPD_SRC_G;
        case RF_C3D_OPD_SRC_B:        return RF_C3D_OPD_OM_SRC_B;
        case RF_C3D_OPD_OM_SRC_B:     return RF_C3D_OPD_SRC_B;
        default:                      return op;
    }
}

static u8 channelOperand(u8 chan) {
    switch (chan) {
        case GX_CH_RED:   return RF_C3D_OPD_SRC_R;
        case GX_CH_GREEN: return RF_C3D_OPD_SRC_G;
        case GX_CH_BLUE:  return RF_C3D_OPD_SRC_B;
        case GX_CH_ALPHA: return RF_C3D_OPD_SRC_ALPHA;
        default:          return RF_C3D_OPD_SRC_ALPHA;
    }
}

static u8 swizzleColorOperand(const RFShaderSwapTableEntry& sw, u32* flags) {
    if (sw.r == GX_CH_RED && sw.g == GX_CH_GREEN && sw.b == GX_CH_BLUE) {
        return RF_C3D_OPD_SRC_COLOR;
    }
    if (sw.r == sw.g && sw.g == sw.b) {
        return channelOperand(sw.r);
    }
    if (flags) *flags |= RF_C3D_TEV_RPT_SWAP_APPROX;
    return RF_C3D_OPD_SRC_COLOR;
}

static u8 scaleGxToC3D(u8 gxScale, u32* flags) {
    switch (gxScale) {
        case GX_CS_SCALE_1:  return RF_C3D_SCALE_1;
        case GX_CS_SCALE_2:  return RF_C3D_SCALE_2;
        case GX_CS_SCALE_4:  return RF_C3D_SCALE_4;
        case GX_CS_DIVIDE_2:
        default:
            if (flags) *flags |= RF_C3D_TEV_RPT_COMBINE_APPROX;
            return RF_C3D_SCALE_1;
    }
}

static void setRegColorArg(RArg& r, TranslateCtx& ctx, int idx) {
    if (ctx.swapColorActive && (int)ctx.swapRegIdx == idx) {
        r.src = RF_C3D_SRC_PREVIOUS;
        r.op = RF_C3D_OPD_SRC_COLOR;
    } else if (ctx.regMap[idx] == REGMAP_BUFFER) {
        r.src = RF_C3D_SRC_PREVIOUS_BUFFER;
        r.op = RF_C3D_OPD_SRC_COLOR;
    } else {
        r.src = RF_C3D_SRC_CONSTANT;
        r.op = RF_C3D_OPD_SRC_COLOR;
        r.cd.kind = RF_C3D_CONST_REG;
        r.cd.sel = (u8)idx;
    }
}

static void setRegAlphaArg(RArg& r, TranslateCtx& ctx, int idx) {
    if (ctx.swapAlphaActive && (int)ctx.swapRegIdx == idx) {
        r.src = RF_C3D_SRC_PREVIOUS;
        r.op = RF_C3D_OPD_SRC_ALPHA;
    } else if (ctx.regMap[idx] == REGMAP_BUFFER) {
        r.src = RF_C3D_SRC_PREVIOUS_BUFFER;
        r.op = RF_C3D_OPD_SRC_ALPHA;
    } else {
        r.src = RF_C3D_SRC_CONSTANT;
        r.op = RF_C3D_OPD_SRC_ALPHA;
        r.cd.kind = RF_C3D_CONST_REG;
        r.cd.sel = (u8)idx;
    }
}

static RArg resolveColorArg(u8 arg, TranslateCtx& ctx,
                            const RFShaderTevStageConfig& stage, u8 texUnit) {
    RArg r;
    memset(&r, 0, sizeof(r));
    r.src = RF_C3D_SRC_PREVIOUS;
    r.op = RF_C3D_OPD_SRC_COLOR;

    const RFShaderSwapTableEntry& texSwap = ctx.cfg->swapTable[stage.texSwapSel & 3];
    const RFShaderSwapTableEntry& rasSwap = ctx.cfg->swapTable[stage.rasSwapSel & 3];
    bool chanZero = (stage.channelId == GX_COLOR_NULL || stage.channelId == GX_COLOR_ZERO);

    switch (arg) {
        case GX_CC_CPREV:
            r.src = ctx.swapColorActive ? (u8)RF_C3D_SRC_PREVIOUS_BUFFER : (u8)RF_C3D_SRC_PREVIOUS;
            r.op = RF_C3D_OPD_SRC_COLOR;
            break;
        case GX_CC_APREV:
            r.src = ctx.swapAlphaActive ? (u8)RF_C3D_SRC_PREVIOUS_BUFFER : (u8)RF_C3D_SRC_PREVIOUS;
            r.op = RF_C3D_OPD_SRC_ALPHA;
            break;
        case GX_CC_C0: setRegColorArg(r, ctx, 0); break;
        case GX_CC_A0: setRegAlphaArg(r, ctx, 0); break;
        case GX_CC_C1: setRegColorArg(r, ctx, 1); break;
        case GX_CC_A1: setRegAlphaArg(r, ctx, 1); break;
        case GX_CC_C2: setRegColorArg(r, ctx, 2); break;
        case GX_CC_A2: setRegAlphaArg(r, ctx, 2); break;
        case GX_CC_TEXC:
            if (texUnit == 0xFF) {
                r.src = RF_C3D_SRC_CONSTANT; r.op = RF_C3D_OPD_SRC_COLOR;
                r.cd.kind = RF_C3D_CONST_ONE; r.isOne = true;
            } else {
                r.src = RF_C3D_SRC_TEXTURE;
                r.op = swizzleColorOperand(texSwap, &ctx.flags);
            }
            break;
        case GX_CC_TEXA:
            if (texUnit == 0xFF) {
                r.src = RF_C3D_SRC_CONSTANT; r.op = RF_C3D_OPD_SRC_COLOR;
                r.cd.kind = RF_C3D_CONST_ONE; r.isOne = true;
            } else {
                r.src = RF_C3D_SRC_TEXTURE;
                r.op = channelOperand(texSwap.a);
            }
            break;
        case GX_CC_TEXRRR:
        case GX_CC_TEXGGG:
        case GX_CC_TEXBBB:
            if (texUnit == 0xFF) {
                r.src = RF_C3D_SRC_CONSTANT; r.op = RF_C3D_OPD_SRC_COLOR;
                r.cd.kind = RF_C3D_CONST_ONE; r.isOne = true;
            } else {
                r.src = RF_C3D_SRC_TEXTURE;
                if (arg == GX_CC_TEXRRR) r.op = channelOperand(texSwap.r);
                else if (arg == GX_CC_TEXGGG) r.op = channelOperand(texSwap.g);
                else r.op = channelOperand(texSwap.b);
            }
            break;
        case GX_CC_RASC:
            if (chanZero) {
                r.src = RF_C3D_SRC_CONSTANT; r.op = RF_C3D_OPD_SRC_COLOR;
                r.cd.kind = RF_C3D_CONST_ZERO; r.isZero = true;
            } else {
                r.src = RF_C3D_SRC_PRIMARY;
                r.op = swizzleColorOperand(rasSwap, &ctx.flags);
            }
            break;
        case GX_CC_RASA:
            if (chanZero) {
                r.src = RF_C3D_SRC_CONSTANT; r.op = RF_C3D_OPD_SRC_COLOR;
                r.cd.kind = RF_C3D_CONST_ZERO; r.isZero = true;
            } else {
                r.src = RF_C3D_SRC_PRIMARY;
                r.op = channelOperand(rasSwap.a);
            }
            break;
        case GX_CC_ONE:
            r.src = RF_C3D_SRC_CONSTANT; r.op = RF_C3D_OPD_SRC_COLOR;
            r.cd.kind = RF_C3D_CONST_ONE; r.isOne = true;
            break;
        case GX_CC_HALF:
            r.src = RF_C3D_SRC_CONSTANT; r.op = RF_C3D_OPD_SRC_COLOR;
            r.cd.kind = RF_C3D_CONST_HALF;
            break;
        case GX_CC_KONST:
            r.src = RF_C3D_SRC_CONSTANT; r.op = RF_C3D_OPD_SRC_COLOR;
            r.cd.kind = RF_C3D_CONST_KONST; r.cd.sel = stage.kcSel;
            break;
        case GX_CC_ZERO:
        default:
            r.src = RF_C3D_SRC_CONSTANT; r.op = RF_C3D_OPD_SRC_COLOR;
            r.cd.kind = RF_C3D_CONST_ZERO; r.isZero = true;
            break;
    }
    return r;
}

static RArg resolveAlphaArg(u8 arg, TranslateCtx& ctx,
                            const RFShaderTevStageConfig& stage, u8 texUnit) {
    RArg r;
    memset(&r, 0, sizeof(r));
    r.src = RF_C3D_SRC_PREVIOUS;
    r.op = RF_C3D_OPD_SRC_ALPHA;

    const RFShaderSwapTableEntry& texSwap = ctx.cfg->swapTable[stage.texSwapSel & 3];
    const RFShaderSwapTableEntry& rasSwap = ctx.cfg->swapTable[stage.rasSwapSel & 3];
    bool chanZero = (stage.channelId == GX_COLOR_NULL || stage.channelId == GX_COLOR_ZERO);

    switch (arg) {
        case GX_CA_APREV:
            r.src = ctx.swapAlphaActive ? (u8)RF_C3D_SRC_PREVIOUS_BUFFER : (u8)RF_C3D_SRC_PREVIOUS;
            r.op = RF_C3D_OPD_SRC_ALPHA;
            break;
        case GX_CA_A0: setRegAlphaArg(r, ctx, 0); break;
        case GX_CA_A1: setRegAlphaArg(r, ctx, 1); break;
        case GX_CA_A2: setRegAlphaArg(r, ctx, 2); break;
        case GX_CA_TEXA:
            if (texUnit == 0xFF) {
                r.src = RF_C3D_SRC_CONSTANT; r.op = RF_C3D_OPD_SRC_ALPHA;
                r.cd.kind = RF_C3D_CONST_ONE; r.isOne = true;
            } else {
                r.src = RF_C3D_SRC_TEXTURE;
                r.op = channelOperand(texSwap.a);
            }
            break;
        case GX_CA_RASA:
            if (chanZero) {
                r.src = RF_C3D_SRC_CONSTANT; r.op = RF_C3D_OPD_SRC_ALPHA;
                r.cd.kind = RF_C3D_CONST_ZERO; r.isZero = true;
            } else {
                r.src = RF_C3D_SRC_PRIMARY;
                r.op = channelOperand(rasSwap.a);
            }
            break;
        case GX_CA_KONST:
            r.src = RF_C3D_SRC_CONSTANT; r.op = RF_C3D_OPD_SRC_ALPHA;
            r.cd.kind = RF_C3D_CONST_KONST; r.cd.sel = stage.kaSel;
            break;
        case GX_CA_ZERO:
        default:
            r.src = RF_C3D_SRC_CONSTANT; r.op = RF_C3D_OPD_SRC_ALPHA;
            r.cd.kind = RF_C3D_CONST_ZERO; r.isZero = true;
            break;
    }
    return r;
}

static void slotFrom(ChanFold& f, int i, const RArg& a) {
    f.src[i] = a.src;
    f.op[i] = a.op;
    f.cd[i] = a.cd;
}

static void slotUnusedColor(ChanFold& f, int i) {
    f.src[i] = RF_C3D_SRC_PREVIOUS;
    f.op[i] = RF_C3D_OPD_SRC_COLOR;
    f.cd[i].kind = RF_C3D_CONST_NONE;
    f.cd[i].sel = 0;
}

static void slotUnusedAlpha(ChanFold& f, int i) {
    f.src[i] = RF_C3D_SRC_PREVIOUS;
    f.op[i] = RF_C3D_OPD_SRC_ALPHA;
    f.cd[i].kind = RF_C3D_CONST_NONE;
    f.cd[i].sel = 0;
}

static void foldChannel(ChanFold& f, const RArg& a, const RArg& b,
                        const RArg& c, const RArg& d,
                        u8 gxOp, u8 gxBias, u8 gxScale, bool alpha, u32* flags) {
    bool za = a.isZero, zb = b.isZero, zc = c.isZero, zd = d.isZero;
    bool biasHandled = false;

    f.func = RF_C3D_FUNC_REPLACE;
    f.scale = scaleGxToC3D(gxScale, flags);

    if (gxOp == GX_TEV_SUB) {
        if (za && zb) {
            f.func = RF_C3D_FUNC_REPLACE;
            slotFrom(f, 0, d);
        } else if (zc) {
            f.func = RF_C3D_FUNC_SUBTRACT;
            slotFrom(f, 0, d);
            slotFrom(f, 1, a);
        } else if (c.isOne) {
            f.func = RF_C3D_FUNC_SUBTRACT;
            slotFrom(f, 0, d);
            slotFrom(f, 1, b);
        } else if (za) {
            f.func = RF_C3D_FUNC_SUBTRACT;
            slotFrom(f, 0, d);
            slotFrom(f, 1, b);
            if (flags) *flags |= RF_C3D_TEV_RPT_COMBINE_APPROX;
        } else if (zb) {
            f.func = RF_C3D_FUNC_SUBTRACT;
            slotFrom(f, 0, d);
            slotFrom(f, 1, a);
            if (flags) *flags |= RF_C3D_TEV_RPT_COMBINE_APPROX;
        } else {
            f.func = RF_C3D_FUNC_SUBTRACT;
            slotFrom(f, 0, d);
            slotFrom(f, 1, b);
            f.dSplit = true;
            f.dsFunc = RF_C3D_FUNC_SUBTRACT;
            f.dsBiasApprox = (gxBias != GX_TB_ZERO) ? 1 : 0;
            f.dsA = a; f.dsB = b; f.dsC = c; f.dsD = d;
        }
    } else {
        if (za && zb) {
            f.func = RF_C3D_FUNC_REPLACE;
            slotFrom(f, 0, d);
        } else if (zc) {
            if (za) {
                f.func = RF_C3D_FUNC_REPLACE;
                slotFrom(f, 0, d);
            } else if (zd) {
                f.func = RF_C3D_FUNC_REPLACE;
                slotFrom(f, 0, a);
            } else if (gxBias == GX_TB_SUBHALF) {
                f.func = RF_C3D_FUNC_ADD_SIGNED;
                biasHandled = true;
                slotFrom(f, 0, a);
                slotFrom(f, 1, d);
            } else {
                f.func = RF_C3D_FUNC_ADD;
                slotFrom(f, 0, a);
                slotFrom(f, 1, d);
            }
        } else if (c.isOne) {
            if (zb) {
                f.func = RF_C3D_FUNC_REPLACE;
                slotFrom(f, 0, d);
            } else if (zd) {
                f.func = RF_C3D_FUNC_REPLACE;
                slotFrom(f, 0, b);
            } else if (gxBias == GX_TB_SUBHALF) {
                f.func = RF_C3D_FUNC_ADD_SIGNED;
                biasHandled = true;
                slotFrom(f, 0, b);
                slotFrom(f, 1, d);
            } else {
                f.func = RF_C3D_FUNC_ADD;
                slotFrom(f, 0, b);
                slotFrom(f, 1, d);
            }
        } else if (za && zd) {
            f.func = RF_C3D_FUNC_MODULATE;
            slotFrom(f, 0, b);
            slotFrom(f, 1, c);
        } else if (zb && zd) {
            f.func = RF_C3D_FUNC_MODULATE;
            slotFrom(f, 0, a);
            RArg cm = c; cm.op = oneMinus(c.op);
            slotFrom(f, 1, cm);
        } else if (za) {
            f.func = RF_C3D_FUNC_MULTIPLY_ADD;
            slotFrom(f, 0, b);
            slotFrom(f, 1, c);
            slotFrom(f, 2, d);
        } else if (zb) {
            f.func = RF_C3D_FUNC_MULTIPLY_ADD;
            slotFrom(f, 0, a);
            RArg cm = c; cm.op = oneMinus(c.op);
            slotFrom(f, 1, cm);
            slotFrom(f, 2, d);
        } else if (zd) {
            f.func = RF_C3D_FUNC_INTERPOLATE;
            slotFrom(f, 0, b);
            slotFrom(f, 1, a);
            slotFrom(f, 2, c);
        } else {
            f.func = RF_C3D_FUNC_INTERPOLATE;
            slotFrom(f, 0, b);
            slotFrom(f, 1, a);
            slotFrom(f, 2, c);
            f.dSplit = true;
            f.dsA = a; f.dsB = b; f.dsC = c; f.dsD = d;
            if (gxBias == GX_TB_SUBHALF) {
                f.dsFunc = RF_C3D_FUNC_ADD_SIGNED;
                f.dsBiasApprox = 0;
            } else if (gxBias == GX_TB_ZERO) {
                f.dsFunc = RF_C3D_FUNC_ADD;
                f.dsBiasApprox = 0;
            } else {
                f.dsFunc = RF_C3D_FUNC_ADD;
                f.dsBiasApprox = 1;
            }
        }
    }

    if (gxBias != GX_TB_ZERO && !biasHandled && !f.dSplit) {
        if (flags) *flags |= RF_C3D_TEV_RPT_COMBINE_APPROX;
    }

    int used = 1;
    switch (f.func) {
        case RF_C3D_FUNC_REPLACE: used = 1; break;
        case RF_C3D_FUNC_MODULATE:
        case RF_C3D_FUNC_ADD:
        case RF_C3D_FUNC_ADD_SIGNED:
        case RF_C3D_FUNC_SUBTRACT: used = 2; break;
        default: used = 3; break;
    }
    for (int i = used; i < 3; i++) {
        if (alpha) slotUnusedAlpha(f, i);
        else slotUnusedColor(f, i);
    }
}

struct ConstSet {
    RFC3DConstDesc items[4];
    int count;
    bool conflict;
};

static void constSetInit(ConstSet& s) {
    s.count = 0;
    s.conflict = false;
}

static void constSetAdd(ConstSet& s, const RFC3DConstDesc& cd) {
    for (int i = 0; i < s.count; i++) {
        if (constDescEqual(s.items[i], cd)) return;
    }
    if (s.count < 4) {
        s.items[s.count++] = cd;
    }
    if (s.count > 1) s.conflict = true;
}

static RFC3DConstDesc constSetPick(const ConstSet& s) {
    RFC3DConstDesc none;
    none.kind = RF_C3D_CONST_NONE;
    none.sel = 0;
    if (s.count == 0) return none;
    for (int i = 0; i < s.count; i++) {
        if (s.items[i].kind == RF_C3D_CONST_KONST) return s.items[i];
    }
    for (int i = 0; i < s.count; i++) {
        if (s.items[i].kind == RF_C3D_CONST_REG) return s.items[i];
    }
    return s.items[0];
}

static int regIdxOfColorArg(u8 arg) {
    switch (arg) {
        case GX_CC_C0: case GX_CC_A0: return 0;
        case GX_CC_C1: case GX_CC_A1: return 1;
        case GX_CC_C2: case GX_CC_A2: return 2;
        default: return -1;
    }
}

static int regIdxOfAlphaArg(u8 arg) {
    switch (arg) {
        case GX_CA_A0: return 0;
        case GX_CA_A1: return 1;
        case GX_CA_A2: return 2;
        default: return -1;
    }
}

static int regIdxOfOutReg(u8 outReg) {
    switch (outReg) {
        case GX_TEVREG0: return 0;
        case GX_TEVREG1: return 1;
        case GX_TEVREG2: return 2;
        default: return -1;
    }
}

static bool fillStage(RFC3DTevStagePlan& sp, const ChanFold& cf, const ChanFold& af) {
    for (int i = 0; i < 3; i++) {
        sp.srcC[i] = cf.src[i];
        sp.opC[i] = cf.op[i];
        sp.srcA[i] = af.src[i];
        sp.opA[i] = af.op[i];
    }
    sp.funcC = cf.func;
    sp.funcA = af.func;
    sp.scaleC = cf.scale;
    sp.scaleA = af.scale;

    ConstSet colorSet, alphaSet;
    constSetInit(colorSet);
    constSetInit(alphaSet);

    for (int i = 0; i < 3; i++) {
        if (cf.src[i] != RF_C3D_SRC_CONSTANT) continue;
        if (cf.cd[i].kind == RF_C3D_CONST_NONE) continue;
        if (isAlphaOperand(cf.op[i])) constSetAdd(alphaSet, cf.cd[i]);
        else constSetAdd(colorSet, cf.cd[i]);
    }
    for (int i = 0; i < 3; i++) {
        if (af.src[i] != RF_C3D_SRC_CONSTANT) continue;
        if (af.cd[i].kind == RF_C3D_CONST_NONE) continue;
        if (isAlphaOperand(af.op[i])) constSetAdd(alphaSet, af.cd[i]);
        else constSetAdd(colorSet, af.cd[i]);
    }

    sp.constColor = constSetPick(colorSet);
    sp.constAlpha = constSetPick(alphaSet);
    return colorSet.conflict || alphaSet.conflict;
}

static void passthroughFold(ChanFold& f, bool alpha) {
    memset(&f, 0, sizeof(f));
    f.func = RF_C3D_FUNC_REPLACE;
    f.scale = RF_C3D_SCALE_1;
    f.src[0] = RF_C3D_SRC_PREVIOUS;
    f.op[0] = alpha ? (u8)RF_C3D_OPD_SRC_ALPHA : (u8)RF_C3D_OPD_SRC_COLOR;
    f.cd[0].kind = RF_C3D_CONST_NONE;
    f.cd[0].sel = 0;
    for (int i = 1; i < 3; i++) {
        if (alpha) slotUnusedAlpha(f, i);
        else slotUnusedColor(f, i);
    }
}

static bool foldNeedsSplit(const ChanFold& f) {
    if (f.func == RF_C3D_FUNC_INTERPOLATE) {
        if (f.src[0] != RF_C3D_SRC_CONSTANT || f.src[1] != RF_C3D_SRC_CONSTANT) return false;
        if (f.cd[0].kind == RF_C3D_CONST_NONE || f.cd[1].kind == RF_C3D_CONST_NONE) return false;
        return !constDescEqual(f.cd[0], f.cd[1]);
    }
    if (f.func == RF_C3D_FUNC_MULTIPLY_ADD) {
        if (f.src[2] != RF_C3D_SRC_CONSTANT || f.cd[2].kind == RF_C3D_CONST_NONE) return false;
        for (int i = 0; i < 2; i++) {
            if (f.src[i] == RF_C3D_SRC_CONSTANT && f.cd[i].kind != RF_C3D_CONST_NONE &&
                !constDescEqual(f.cd[i], f.cd[2])) {
                return true;
            }
        }
        return false;
    }
    return false;
}

static bool buildSplitFolds(const ChanFold& f, bool alpha,
                            ChanFold& outA, ChanFold& outB, bool& needsPrevBuf) {
    memset(&outA, 0, sizeof(outA));
    memset(&outB, 0, sizeof(outB));
    needsPrevBuf = false;

    if (f.func == RF_C3D_FUNC_INTERPOLATE) {
        outA.func = RF_C3D_FUNC_MODULATE;
        outA.scale = RF_C3D_SCALE_1;
        outA.src[0] = f.src[0]; outA.op[0] = f.op[0]; outA.cd[0] = f.cd[0];
        outA.src[1] = f.src[2]; outA.op[1] = f.op[2]; outA.cd[1] = f.cd[2];
        if (alpha) slotUnusedAlpha(outA, 2);
        else slotUnusedColor(outA, 2);

        outB.func = RF_C3D_FUNC_MULTIPLY_ADD;
        outB.scale = f.scale;
        outB.src[0] = f.src[1]; outB.op[0] = f.op[1]; outB.cd[0] = f.cd[1];
        outB.src[1] = f.src[2]; outB.op[1] = oneMinus(f.op[2]); outB.cd[1] = f.cd[2];
        if (f.src[2] == RF_C3D_SRC_PREVIOUS) {
            outB.src[1] = RF_C3D_SRC_PREVIOUS_BUFFER;
            needsPrevBuf = true;
        }
        outB.src[2] = RF_C3D_SRC_PREVIOUS;
        outB.op[2] = alpha ? (u8)RF_C3D_OPD_SRC_ALPHA : (u8)RF_C3D_OPD_SRC_COLOR;
        outB.cd[2].kind = RF_C3D_CONST_NONE;
        outB.cd[2].sel = 0;
        return true;
    }

    if (f.func == RF_C3D_FUNC_MULTIPLY_ADD) {
        outA.func = RF_C3D_FUNC_MODULATE;
        outA.scale = RF_C3D_SCALE_1;
        outA.src[0] = f.src[0]; outA.op[0] = f.op[0]; outA.cd[0] = f.cd[0];
        outA.src[1] = f.src[1]; outA.op[1] = f.op[1]; outA.cd[1] = f.cd[1];
        if (alpha) slotUnusedAlpha(outA, 2);
        else slotUnusedColor(outA, 2);

        outB.func = RF_C3D_FUNC_ADD;
        outB.scale = f.scale;
        outB.src[0] = RF_C3D_SRC_PREVIOUS;
        outB.op[0] = alpha ? (u8)RF_C3D_OPD_SRC_ALPHA : (u8)RF_C3D_OPD_SRC_COLOR;
        outB.cd[0].kind = RF_C3D_CONST_NONE;
        outB.cd[0].sel = 0;
        outB.src[1] = f.src[2]; outB.op[1] = f.op[2]; outB.cd[1] = f.cd[2];
        if (alpha) slotUnusedAlpha(outB, 2);
        else slotUnusedColor(outB, 2);
        return true;
    }

    return false;
}

static void buildLerpFold(ChanFold& f, const ChanFold& src, bool alpha) {
    memset(&f, 0, sizeof(f));
    f.func = RF_C3D_FUNC_INTERPOLATE;
    f.scale = RF_C3D_SCALE_1;
    slotFrom(f, 0, src.dsB);
    slotFrom(f, 1, src.dsA);
    slotFrom(f, 2, src.dsC);
    (void)alpha;
}

static void buildDCombineFold(ChanFold& f, const ChanFold& src, bool alpha,
                              bool& needsBuf) {
    memset(&f, 0, sizeof(f));
    needsBuf = false;
    f.func = src.dsFunc;
    f.scale = src.scale;

    RArg prev;
    memset(&prev, 0, sizeof(prev));
    prev.src = RF_C3D_SRC_PREVIOUS;
    prev.op = alpha ? (u8)RF_C3D_OPD_SRC_ALPHA : (u8)RF_C3D_OPD_SRC_COLOR;
    prev.cd.kind = RF_C3D_CONST_NONE;

    RArg dd = src.dsD;
    if (dd.src == RF_C3D_SRC_PREVIOUS) {
        dd.src = RF_C3D_SRC_PREVIOUS_BUFFER;
        needsBuf = true;
    }

    if (src.dsFunc == RF_C3D_FUNC_SUBTRACT) {
        slotFrom(f, 0, dd);
        slotFrom(f, 1, prev);
    } else {
        slotFrom(f, 0, prev);
        slotFrom(f, 1, dd);
    }
    if (alpha) slotUnusedAlpha(f, 2);
    else slotUnusedColor(f, 2);
}

static bool dSignedEligible(const ChanFold& fold, int kind, bool alpha) {
    if (kind != 2) return false;
    if (!fold.dSplit) return false;
    if (fold.dsFunc != RF_C3D_FUNC_ADD) return false;
    if (fold.dsBiasApprox) return false;
    if (fold.dsD.src != RF_C3D_SRC_CONSTANT) return false;
    if (fold.dsD.cd.kind != RF_C3D_CONST_REG) return false;
    u8 want = alpha ? (u8)RF_C3D_OPD_SRC_ALPHA : (u8)RF_C3D_OPD_SRC_COLOR;
    return fold.dsD.op == want;
}

static int countConstByteReaders(const ChanFold& cB, const ChanFold& aB,
                                 bool alphaBytes) {
    int n = 0;
    for (int i = 0; i < 3; i++) {
        if (cB.src[i] == RF_C3D_SRC_CONSTANT &&
            cB.cd[i].kind != RF_C3D_CONST_NONE &&
            isAlphaOperand(cB.op[i]) == alphaBytes) n++;
        if (aB.src[i] == RF_C3D_SRC_CONSTANT &&
            aB.cd[i].kind != RF_C3D_CONST_NONE &&
            isAlphaOperand(aB.op[i]) == alphaBytes) n++;
    }
    return n;
}

static int planChannel(const ChanFold& f, bool alpha,
                       ChanFold& outA, ChanFold& outB, bool& needsBuf) {
    needsBuf = false;
    if (f.dSplit) {
        ChanFold lerp;
        buildLerpFold(lerp, f, alpha);
        if (!foldNeedsSplit(lerp)) {
            outA = lerp;
            buildDCombineFold(outB, f, alpha, needsBuf);
            return 2;
        }
    }
    if (foldNeedsSplit(f)) {
        bool nb = false;
        if (buildSplitFolds(f, alpha, outA, outB, nb)) {
            needsBuf = nb;
            return 1;
        }
    }
    return 0;
}

}

bool rfC3DTevTranslate(const RFShaderConfig* cfg, RFC3DTevPlan* out) {
    if (!cfg || !out) return false;

    memset(out, 0, sizeof(*out));
    for (int i = 0; i < 8; i++) out->unitForTexMap[i] = 0xFF;

    TranslateCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.cfg = cfg;
    ctx.flags = 0;
    for (int i = 0; i < 8; i++) ctx.unitForTexMap[i] = 0xFF;
    ctx.regMap[0] = REGMAP_CONST;
    ctx.regMap[1] = REGMAP_CONST;
    ctx.regMap[2] = REGMAP_CONST;
    ctx.bufferElected = false;
    ctx.bufferRegIdx = 0xFF;
    ctx.regSwapPlanned = false;
    ctx.swapAborted = false;
    ctx.swapColorEligible = false;
    ctx.swapAlphaEligible = false;
    ctx.swapColorActive = false;
    ctx.swapAlphaActive = false;
    ctx.swapRegIdx = 0xFF;
    ctx.swapWriterStage = -1;
    ctx.swapReaderStage = -1;
    ctx.swapSetupStage = -1;
    ctx.swapSetupEmitIdx = -1;

    int total = cfg->numTevStages;
    if (total < 0) total = 0;
    if (total > RF_SHADER_MAX_TEV_STAGES) total = RF_SHADER_MAX_TEV_STAGES;

    int survivorIdx[RF_SHADER_MAX_TEV_STAGES];
    int survivorCount = 0;

    if (total <= RF_C3D_TEV_MAX_STAGES) {
        for (int i = 0; i < total; i++) survivorIdx[survivorCount++] = i;
    } else {
        for (int i = 0; i < RF_C3D_TEV_MAX_STAGES - 1; i++) survivorIdx[survivorCount++] = i;
        survivorIdx[survivorCount++] = total - 1;
        ctx.flags |= RF_C3D_TEV_RPT_TRUNCATED;
    }

    if (cfg->numIndStages > 0) {
        ctx.flags |= RF_C3D_TEV_RPT_INDIRECT_SKIPPED;
    } else {
        for (int s = 0; s < survivorCount; s++) {
            const RFShaderTevStageConfig& stage = cfg->tevStages[survivorIdx[s]];
            if (stage.indTexMtxId != GX_ITM_OFF) {
                ctx.flags |= RF_C3D_TEV_RPT_INDIRECT_SKIPPED;
                break;
            }
        }
    }

    u8 mapOrder[8];
    int mapCount = 0;
    bool mapSeen[8] = { false, false, false, false, false, false, false, false };
    for (int s = 0; s < survivorCount; s++) {
        const RFShaderTevStageConfig& stage = cfg->tevStages[survivorIdx[s]];
        bool usesTex = false;
        u8 ca = stage.color.a, cb = stage.color.b, cc = stage.color.c, cd = stage.color.d;
        u8 aa = stage.alpha.a, ab = stage.alpha.b, ac = stage.alpha.c, ad = stage.alpha.d;
        if (ca == GX_CC_TEXC || ca == GX_CC_TEXA || cb == GX_CC_TEXC || cb == GX_CC_TEXA ||
            cc == GX_CC_TEXC || cc == GX_CC_TEXA || cd == GX_CC_TEXC || cd == GX_CC_TEXA) usesTex = true;
        if (aa == GX_CA_TEXA || ab == GX_CA_TEXA || ac == GX_CA_TEXA || ad == GX_CA_TEXA) usesTex = true;
        if (!usesTex) continue;
        if (stage.texMapId >= 8) continue;
        if (!mapSeen[stage.texMapId]) {
            mapSeen[stage.texMapId] = true;
            if (mapCount < 8) mapOrder[mapCount++] = stage.texMapId;
        }
    }
    int assigned = 0;
    for (int i = 0; i < mapCount; i++) {
        if (assigned < 3) {
            ctx.unitForTexMap[mapOrder[i]] = (u8)assigned;
            out->unitForTexMap[mapOrder[i]] = (u8)assigned;
            assigned++;
        } else {
            ctx.unitForTexMap[mapOrder[i]] = 0xFF;
            out->unitForTexMap[mapOrder[i]] = 0xFF;
            ctx.flags |= RF_C3D_TEV_RPT_TEXMAP_DROPPED;
        }
    }

    int writerCount[3] = { 0, 0, 0 };
    int writerStage[3] = { -1, -1, -1 };
    int firstReader[3] = { 1000, 1000, 1000 };
    int lastReader[3] = { -1, -1, -1 };
    bool splitOut = false;

    for (int s = 0; s < survivorCount; s++) {
        const RFShaderTevStageConfig& stage = cfg->tevStages[survivorIdx[s]];

        int cOut = regIdxOfOutReg(stage.color.outReg);
        int aOut = regIdxOfOutReg(stage.alpha.outReg);
        if (stage.color.outReg != stage.alpha.outReg) splitOut = true;
        if (cOut >= 0) { writerCount[cOut]++; if (writerStage[cOut] < 0) writerStage[cOut] = s; }
        if (aOut >= 0 && aOut != cOut) { writerCount[aOut]++; if (writerStage[aOut] < 0) writerStage[aOut] = s; }

        int cri[4] = {
            regIdxOfColorArg(stage.color.a), regIdxOfColorArg(stage.color.b),
            regIdxOfColorArg(stage.color.c), regIdxOfColorArg(stage.color.d)
        };
        for (int k = 0; k < 4; k++) {
            if (cri[k] >= 0) {
                if (s < firstReader[cri[k]]) firstReader[cri[k]] = s;
                if (s > lastReader[cri[k]]) lastReader[cri[k]] = s;
            }
        }
        int ari[4] = {
            regIdxOfAlphaArg(stage.alpha.a), regIdxOfAlphaArg(stage.alpha.b),
            regIdxOfAlphaArg(stage.alpha.c), regIdxOfAlphaArg(stage.alpha.d)
        };
        for (int k = 0; k < 4; k++) {
            if (ari[k] >= 0) {
                if (s < firstReader[ari[k]]) firstReader[ari[k]] = s;
                if (s > lastReader[ari[k]]) lastReader[ari[k]] = s;
            }
        }
    }

    int writtenRegs = 0;
    int writtenRegIdx = -1;
    for (int i = 0; i < 3; i++) {
        if (writerCount[i] > 0) { writtenRegs++; writtenRegIdx = i; }
    }

    if (writtenRegs == 1 && writerCount[writtenRegIdx] == 1) {
        int reg = writtenRegIdx;
        int w = writerStage[reg];
        int fr = firstReader[reg];
        int lr = lastReader[reg];
        bool prevReadAfterWriter = false;
        for (int s = w + 1; s < survivorCount; s++) {
            const RFShaderTevStageConfig& stage = cfg->tevStages[survivorIdx[s]];
            u8 cca[4] = { stage.color.a, stage.color.b, stage.color.c, stage.color.d };
            for (int k = 0; k < 4; k++) {
                if (cca[k] == GX_CC_CPREV || cca[k] == GX_CC_APREV) prevReadAfterWriter = true;
            }
            if (stage.alpha.a == GX_CA_APREV || stage.alpha.b == GX_CA_APREV ||
                stage.alpha.c == GX_CA_APREV || stage.alpha.d == GX_CA_APREV) {
                prevReadAfterWriter = true;
            }
        }
        bool electOk = !splitOut && w >= 1 && w <= 3 && fr >= w + 2 &&
                       fr < 1000 && !prevReadAfterWriter;
        if (electOk) {
            ctx.regMap[reg] = REGMAP_BUFFER;
            ctx.bufferElected = true;
            ctx.bufferRegIdx = (u8)reg;
            out->usesPrevBuffer = 1;
        } else if (w >= 1 && fr == w + 1 && lr == w + 1 && fr < survivorCount) {
            const RFShaderTevStageConfig& wr = cfg->tevStages[survivorIdx[w]];
            const RFShaderTevStageConfig& setup = cfg->tevStages[survivorIdx[w - 1]];
            u8 regEnum = (u8)(GX_TEVREG0 + reg);
            bool colorElig = (wr.color.outReg == regEnum) &&
                             (setup.color.outReg == GX_TEVPREV);
            bool alphaElig = (wr.alpha.outReg == regEnum) &&
                             (setup.alpha.outReg == GX_TEVPREV);
            if (colorElig || alphaElig) {
                ctx.regSwapPlanned = true;
                ctx.swapColorEligible = colorElig;
                ctx.swapAlphaEligible = alphaElig;
                ctx.swapRegIdx = (u8)reg;
                ctx.swapWriterStage = w;
                ctx.swapReaderStage = fr;
                ctx.swapSetupStage = w - 1;
            }
        }
    }

    if (!ctx.bufferElected && !ctx.regSwapPlanned) {
        for (int i = 0; i < 3; i++) {
            if (writerCount[i] > 0) {
                ctx.flags |= RF_C3D_TEV_RPT_REG_APPROX;
                break;
            }
        }
    } else if (ctx.bufferElected && (writtenRegs > 1 || splitOut)) {
        ctx.flags |= RF_C3D_TEV_RPT_REG_APPROX;
    }
    if (splitOut) ctx.flags |= RF_C3D_TEV_RPT_REG_APPROX;

    int emit = 0;
    for (int s = 0; s < survivorCount; s++) {
        if (emit >= RF_C3D_TEV_MAX_STAGES) {
            ctx.flags |= RF_C3D_TEV_RPT_TRUNCATED;
            break;
        }
        const RFShaderTevStageConfig& stage = cfg->tevStages[survivorIdx[s]];

        ctx.swapColorActive = false;
        ctx.swapAlphaActive = false;
        if (ctx.regSwapPlanned && !ctx.swapAborted && s == ctx.swapReaderStage) {
            bool bufClobbered = (ctx.swapSetupEmitIdx < 0);
            for (int i = ctx.swapSetupEmitIdx + 1; i < emit; i++) {
                if (out->stages[i].bufUpdateRgb || out->stages[i].bufUpdateAlpha) {
                    bufClobbered = true;
                }
            }
            if (!bufClobbered) {
                ctx.swapColorActive = ctx.swapColorEligible;
                ctx.swapAlphaActive = ctx.swapAlphaEligible;
            } else {
                ctx.flags |= RF_C3D_TEV_RPT_REG_APPROX;
            }
        }

        u8 texUnit = 0xFF;
        if (stage.texMapId < 8) texUnit = ctx.unitForTexMap[stage.texMapId];

        RArg ca = resolveColorArg(stage.color.a, ctx, stage, texUnit);
        RArg cb = resolveColorArg(stage.color.b, ctx, stage, texUnit);
        RArg cc = resolveColorArg(stage.color.c, ctx, stage, texUnit);
        RArg cd = resolveColorArg(stage.color.d, ctx, stage, texUnit);

        RArg aa = resolveAlphaArg(stage.alpha.a, ctx, stage, texUnit);
        RArg ab = resolveAlphaArg(stage.alpha.b, ctx, stage, texUnit);
        RArg ac = resolveAlphaArg(stage.alpha.c, ctx, stage, texUnit);
        RArg ad = resolveAlphaArg(stage.alpha.d, ctx, stage, texUnit);

        ChanFold cf;
        memset(&cf, 0, sizeof(cf));
        if (stage.color.op >= GX_TEV_COMP_R8_GT) {
            cf.func = RF_C3D_FUNC_REPLACE;
            slotFrom(cf, 0, cd);
            slotUnusedColor(cf, 1);
            slotUnusedColor(cf, 2);
            cf.scale = RF_C3D_SCALE_1;
            ctx.flags |= RF_C3D_TEV_RPT_COMPARE_APPROX;
        } else {
            foldChannel(cf, ca, cb, cc, cd, stage.color.op,
                        stage.color.bias, stage.color.scale, false, &ctx.flags);
        }

        ChanFold af;
        memset(&af, 0, sizeof(af));
        if (stage.alpha.op >= GX_TEV_COMP_R8_GT) {
            af.func = RF_C3D_FUNC_REPLACE;
            slotFrom(af, 0, ad);
            slotUnusedAlpha(af, 1);
            slotUnusedAlpha(af, 2);
            af.scale = RF_C3D_SCALE_1;
            ctx.flags |= RF_C3D_TEV_RPT_COMPARE_APPROX;
        } else {
            foldChannel(af, aa, ab, ac, ad, stage.alpha.op,
                        stage.alpha.bias, stage.alpha.scale, true, &ctx.flags);
        }

        bool didSplit = false;
        ChanFold cA, cB, aA, aB;
        bool cNeedsBuf = false;
        bool aNeedsBuf = false;
        int cKind = planChannel(cf, false, cA, cB, cNeedsBuf);
        int aKind = planChannel(af, true, aA, aB, aNeedsBuf);
        bool wantSplit = (cKind != 0) || (aKind != 0);

        if (wantSplit && !ctx.bufferElected &&
            emit + 2 + (survivorCount - s - 1) <= RF_C3D_TEV_MAX_STAGES) {
            if (cKind == 0) {
                passthroughFold(cA, false);
                cB = cf;
            }
            if (aKind == 0) {
                passthroughFold(aA, true);
                aB = af;
            }

            bool needBuf = cNeedsBuf || aNeedsBuf;
            bool ok = true;
            if (needBuf && (emit < 1 || emit - 1 >= 4)) ok = false;

            if (ok) {
                RFC3DTevStagePlan spA;
                RFC3DTevStagePlan spB;
                memset(&spA, 0, sizeof(spA));
                memset(&spB, 0, sizeof(spB));
                spA.texUnit = texUnit;
                spB.texUnit = texUnit;
                bool confA = fillStage(spA, cA, aA);
                bool confB = fillStage(spB, cB, aB);
                if (!confA && !confB) {
                    if (dSignedEligible(cf, cKind, false) &&
                        countConstByteReaders(cB, aB, false) == 1) {
                        spB.dSignedC = 1;
                    }
                    if (dSignedEligible(af, aKind, true) &&
                        countConstByteReaders(cB, aB, true) == 1) {
                        spB.dSignedA = 1;
                    }
                    if (needBuf) {
                        out->stages[emit - 1].bufUpdateRgb = 1;
                        out->stages[emit - 1].bufUpdateAlpha = 1;
                        out->usesPrevBuffer = 1;
                    }
                    out->stages[emit++] = spA;
                    out->stages[emit++] = spB;
                    didSplit = true;

                    bool cApprox = cf.dSplit && (cKind != 2 || cf.dsBiasApprox);
                    bool aApprox = af.dSplit && (aKind != 2 || af.dsBiasApprox);
                    if (cApprox || aApprox) {
                        ctx.flags |= RF_C3D_TEV_RPT_COMBINE_APPROX;
                    }
                }
            }
        }

        if (!didSplit) {
            if (cf.dSplit || af.dSplit) {
                ctx.flags |= RF_C3D_TEV_RPT_COMBINE_APPROX;
            }
            RFC3DTevStagePlan sp;
            memset(&sp, 0, sizeof(sp));
            sp.texUnit = texUnit;
            if (fillStage(sp, cf, af)) {
                ctx.flags |= RF_C3D_TEV_RPT_KONST_CONFLICT;
            }
            out->stages[emit++] = sp;
        }

        if (ctx.bufferElected && s == writerStage[ctx.bufferRegIdx]) {
            out->stages[emit - 1].bufUpdateRgb = 1;
            out->stages[emit - 1].bufUpdateAlpha = 1;
        }

        if (ctx.regSwapPlanned && !ctx.swapAborted && s == ctx.swapSetupStage) {
            if (didSplit) {
                ctx.swapAborted = true;
                ctx.flags |= RF_C3D_TEV_RPT_REG_APPROX;
            } else {
                ctx.swapSetupEmitIdx = emit - 1;
            }
        }

        if ((ctx.swapColorActive || ctx.swapAlphaActive) &&
            ctx.swapSetupEmitIdx >= 0) {
            if (ctx.swapColorActive) {
                out->stages[ctx.swapSetupEmitIdx].bufUpdateRgb = 1;
            }
            if (ctx.swapAlphaActive) {
                out->stages[ctx.swapSetupEmitIdx].bufUpdateAlpha = 1;
            }
            out->usesPrevBuffer = 1;
            ctx.swapColorActive = false;
            ctx.swapAlphaActive = false;
        }
    }

    out->numStages = (u8)emit;

    out->alphaTestEnabled = cfg->alphaCompareEnabled ? 1 : 0;
    if (cfg->alphaCompareEnabled) {
        u8 comp0 = cfg->alphaCompare.comp0;
        u8 ref0 = cfg->alphaCompare.ref0;
        u8 comp1 = cfg->alphaCompare.comp1;
        u8 ref1 = cfg->alphaCompare.ref1;
        if (comp0 == GX_ALWAYS && comp1 != GX_ALWAYS) {
            out->alphaTestFunc = comp1;
            out->alphaTestRef = ref1;
        } else if (comp1 != GX_ALWAYS && comp0 != GX_ALWAYS) {
            out->alphaTestFunc = comp0;
            out->alphaTestRef = ref0;
            ctx.flags |= RF_C3D_TEV_RPT_DUAL_ALPHA_TEST;
        } else {
            out->alphaTestFunc = comp0;
            out->alphaTestRef = ref0;
        }
    } else {
        out->alphaTestFunc = GX_ALWAYS;
        out->alphaTestRef = 0;
    }

    out->reportFlags = ctx.flags;
    return true;
}

namespace {

std::unordered_map<u64, RFC3DTevPlan> g_tevCache;

}

const RFC3DTevPlan* rfC3DTevPlanCacheGet(u64 shaderHash,
                                               const RFShaderConfig* cfg) {
    auto it = g_tevCache.find(shaderHash);
    if (it != g_tevCache.end()) {
        return &it->second;
    }
    RFC3DTevPlan prog;
    if (!rfC3DTevTranslate(cfg, &prog)) {
        return nullptr;
    }
    auto res = g_tevCache.emplace(shaderHash, prog);
    const RFC3DTevPlan* stored = &res.first->second;
    return stored;
}

void rfC3DTevPlanCacheClear(void) {
    g_tevCache.clear();
}

#ifdef __3DS__

#include "backend_c3d_internal.h"

#define RF_CTRU_COMPAT_CITRO3D
#include <rainfall/platform/ctru_compat.h>

namespace {

static inline u8 f2b(float v) {
    float x = v * 255.0f + 0.5f;
    if (x < 0.0f) x = 0.0f;
    if (x > 255.0f) x = 255.0f;
    return (u8)x;
}

static void konstColorRGB(u8 sel, const float kColor[4][4], float out[3]) {
    float frac = -1.0f;
    switch (sel) {
        case GX_TEV_KCSEL_1:   frac = 1.0f;   break;
        case GX_TEV_KCSEL_7_8: frac = 0.875f; break;
        case GX_TEV_KCSEL_3_4: frac = 0.75f;  break;
        case GX_TEV_KCSEL_5_8: frac = 0.625f; break;
        case GX_TEV_KCSEL_1_2: frac = 0.5f;   break;
        case GX_TEV_KCSEL_3_8: frac = 0.375f; break;
        case GX_TEV_KCSEL_1_4: frac = 0.25f;  break;
        case GX_TEV_KCSEL_1_8: frac = 0.125f; break;
        default: break;
    }
    if (frac >= 0.0f) {
        out[0] = out[1] = out[2] = frac;
        return;
    }
    int idx = 0;
    int comp = -1;
    switch (sel) {
        case GX_TEV_KCSEL_K0: idx = 0; comp = -1; break;
        case GX_TEV_KCSEL_K1: idx = 1; comp = -1; break;
        case GX_TEV_KCSEL_K2: idx = 2; comp = -1; break;
        case GX_TEV_KCSEL_K3: idx = 3; comp = -1; break;
        case GX_TEV_KCSEL_K0_R: idx = 0; comp = 0; break;
        case GX_TEV_KCSEL_K1_R: idx = 1; comp = 0; break;
        case GX_TEV_KCSEL_K2_R: idx = 2; comp = 0; break;
        case GX_TEV_KCSEL_K3_R: idx = 3; comp = 0; break;
        case GX_TEV_KCSEL_K0_G: idx = 0; comp = 1; break;
        case GX_TEV_KCSEL_K1_G: idx = 1; comp = 1; break;
        case GX_TEV_KCSEL_K2_G: idx = 2; comp = 1; break;
        case GX_TEV_KCSEL_K3_G: idx = 3; comp = 1; break;
        case GX_TEV_KCSEL_K0_B: idx = 0; comp = 2; break;
        case GX_TEV_KCSEL_K1_B: idx = 1; comp = 2; break;
        case GX_TEV_KCSEL_K2_B: idx = 2; comp = 2; break;
        case GX_TEV_KCSEL_K3_B: idx = 3; comp = 2; break;
        case GX_TEV_KCSEL_K0_A: idx = 0; comp = 3; break;
        case GX_TEV_KCSEL_K1_A: idx = 1; comp = 3; break;
        case GX_TEV_KCSEL_K2_A: idx = 2; comp = 3; break;
        case GX_TEV_KCSEL_K3_A: idx = 3; comp = 3; break;
        default: idx = 0; comp = -1; break;
    }
    if (comp < 0) {
        out[0] = kColor[idx][0];
        out[1] = kColor[idx][1];
        out[2] = kColor[idx][2];
    } else {
        float v = kColor[idx][comp];
        out[0] = out[1] = out[2] = v;
    }
}

static float konstAlphaVal(u8 sel, const float kColor[4][4]) {
    switch (sel) {
        case GX_TEV_KASEL_1:   return 1.0f;
        case GX_TEV_KASEL_7_8: return 0.875f;
        case GX_TEV_KASEL_3_4: return 0.75f;
        case GX_TEV_KASEL_5_8: return 0.625f;
        case GX_TEV_KASEL_1_2: return 0.5f;
        case GX_TEV_KASEL_3_8: return 0.375f;
        case GX_TEV_KASEL_1_4: return 0.25f;
        case GX_TEV_KASEL_1_8: return 0.125f;
        case GX_TEV_KASEL_K0_R: return kColor[0][0];
        case GX_TEV_KASEL_K1_R: return kColor[1][0];
        case GX_TEV_KASEL_K2_R: return kColor[2][0];
        case GX_TEV_KASEL_K3_R: return kColor[3][0];
        case GX_TEV_KASEL_K0_G: return kColor[0][1];
        case GX_TEV_KASEL_K1_G: return kColor[1][1];
        case GX_TEV_KASEL_K2_G: return kColor[2][1];
        case GX_TEV_KASEL_K3_G: return kColor[3][1];
        case GX_TEV_KASEL_K0_B: return kColor[0][2];
        case GX_TEV_KASEL_K1_B: return kColor[1][2];
        case GX_TEV_KASEL_K2_B: return kColor[2][2];
        case GX_TEV_KASEL_K3_B: return kColor[3][2];
        case GX_TEV_KASEL_K0_A: return kColor[0][3];
        case GX_TEV_KASEL_K1_A: return kColor[1][3];
        case GX_TEV_KASEL_K2_A: return kColor[2][3];
        case GX_TEV_KASEL_K3_A: return kColor[3][3];
        default: return 1.0f;
    }
}

static void evalConstColorRGB(const RFC3DConstDesc& cd,
                              const RFGPUFragUniforms* frag, float out[3]) {
    switch (cd.kind) {
        case RF_C3D_CONST_KONST:
            konstColorRGB(cd.sel, frag->kColor, out);
            break;
        case RF_C3D_CONST_REG: {
            int n = cd.sel + 1;
            out[0] = frag->tevReg[n][0];
            out[1] = frag->tevReg[n][1];
            out[2] = frag->tevReg[n][2];
            break;
        }
        case RF_C3D_CONST_HALF: out[0] = out[1] = out[2] = 0.5f; break;
        case RF_C3D_CONST_ZERO: out[0] = out[1] = out[2] = 0.0f; break;
        case RF_C3D_CONST_ONE:
        case RF_C3D_CONST_NONE:
        default: out[0] = out[1] = out[2] = 1.0f; break;
    }
}

static float evalConstAlpha(const RFC3DConstDesc& cd,
                            const RFGPUFragUniforms* frag) {
    switch (cd.kind) {
        case RF_C3D_CONST_KONST: return konstAlphaVal(cd.sel, frag->kColor);
        case RF_C3D_CONST_REG:   return frag->tevReg[cd.sel + 1][3];
        case RF_C3D_CONST_HALF:  return 0.5f;
        case RF_C3D_CONST_ZERO:  return 0.0f;
        case RF_C3D_CONST_ONE:
        case RF_C3D_CONST_NONE:
        default:                 return 1.0f;
    }
}

static GPU_TEVSRC srcToC3D(u8 src, u8 texUnit) {
    switch (src) {
        case RF_C3D_SRC_PRIMARY:         return GPU_PRIMARY_COLOR;
        case RF_C3D_SRC_TEXTURE:         return (GPU_TEVSRC)(GPU_TEXTURE0 +
                                                (texUnit <= 3 ? texUnit : 0));
        case RF_C3D_SRC_PREVIOUS:        return GPU_PREVIOUS;
        case RF_C3D_SRC_PREVIOUS_BUFFER: return GPU_PREVIOUS_BUFFER;
        case RF_C3D_SRC_CONSTANT:        return GPU_CONSTANT;
        default:                         return GPU_PREVIOUS;
    }
}

static GPU_TEVOP_RGB opToC3DRgb(u8 op) {
    switch (op) {
        case RF_C3D_OPD_SRC_COLOR:     return GPU_TEVOP_RGB_SRC_COLOR;
        case RF_C3D_OPD_OM_SRC_COLOR:  return GPU_TEVOP_RGB_ONE_MINUS_SRC_COLOR;
        case RF_C3D_OPD_SRC_ALPHA:     return GPU_TEVOP_RGB_SRC_ALPHA;
        case RF_C3D_OPD_OM_SRC_ALPHA:  return GPU_TEVOP_RGB_ONE_MINUS_SRC_ALPHA;
        case RF_C3D_OPD_SRC_R:         return GPU_TEVOP_RGB_SRC_R;
        case RF_C3D_OPD_OM_SRC_R:      return GPU_TEVOP_RGB_ONE_MINUS_SRC_R;
        case RF_C3D_OPD_SRC_G:         return GPU_TEVOP_RGB_SRC_G;
        case RF_C3D_OPD_OM_SRC_G:      return GPU_TEVOP_RGB_ONE_MINUS_SRC_G;
        case RF_C3D_OPD_SRC_B:         return GPU_TEVOP_RGB_SRC_B;
        case RF_C3D_OPD_OM_SRC_B:      return GPU_TEVOP_RGB_ONE_MINUS_SRC_B;
        default:                       return GPU_TEVOP_RGB_SRC_COLOR;
    }
}

static GPU_TEVOP_A opToC3DAlpha(u8 op) {
    switch (op) {
        case RF_C3D_OPD_SRC_COLOR:
        case RF_C3D_OPD_SRC_ALPHA:     return GPU_TEVOP_A_SRC_ALPHA;
        case RF_C3D_OPD_OM_SRC_COLOR:
        case RF_C3D_OPD_OM_SRC_ALPHA:  return GPU_TEVOP_A_ONE_MINUS_SRC_ALPHA;
        case RF_C3D_OPD_SRC_R:         return GPU_TEVOP_A_SRC_R;
        case RF_C3D_OPD_OM_SRC_R:      return GPU_TEVOP_A_ONE_MINUS_SRC_R;
        case RF_C3D_OPD_SRC_G:         return GPU_TEVOP_A_SRC_G;
        case RF_C3D_OPD_OM_SRC_G:      return GPU_TEVOP_A_ONE_MINUS_SRC_G;
        case RF_C3D_OPD_SRC_B:         return GPU_TEVOP_A_SRC_B;
        case RF_C3D_OPD_OM_SRC_B:      return GPU_TEVOP_A_ONE_MINUS_SRC_B;
        default:                       return GPU_TEVOP_A_SRC_ALPHA;
    }
}

static GPU_COMBINEFUNC funcToC3D(u8 f) {
    switch (f) {
        case RF_C3D_FUNC_REPLACE:      return GPU_REPLACE;
        case RF_C3D_FUNC_MODULATE:     return GPU_MODULATE;
        case RF_C3D_FUNC_ADD:          return GPU_ADD;
        case RF_C3D_FUNC_ADD_SIGNED:   return GPU_ADD_SIGNED;
        case RF_C3D_FUNC_INTERPOLATE:  return GPU_INTERPOLATE;
        case RF_C3D_FUNC_SUBTRACT:     return GPU_SUBTRACT;
        case RF_C3D_FUNC_MULTIPLY_ADD: return GPU_MULTIPLY_ADD;
        case RF_C3D_FUNC_ADD_MULTIPLY: return GPU_ADD_MULTIPLY;
        default:                       return GPU_REPLACE;
    }
}

static GPU_TEVSCALE scaleToC3D(u8 s) {
    switch (s) {
        case RF_C3D_SCALE_2: return GPU_TEVSCALE_2;
        case RF_C3D_SCALE_4: return GPU_TEVSCALE_4;
        default:             return GPU_TEVSCALE_1;
    }
}

}

void rfC3DTevApply(const RFC3DTevPlan* prog, const RFGPUFragUniforms* frag) {
    if (!prog) return;

    static const RFGPUFragUniforms s_defaultFrag = {};
    if (!frag) frag = &s_defaultFrag;

    int n = prog->numStages;
    if (n > RF_C3D_TEV_MAX_STAGES) n = RF_C3D_TEV_MAX_STAGES;

    for (int i = 0; i < n; i++) {
        const RFC3DTevStagePlan& sp = prog->stages[i];
        C3D_TexEnv* env = C3D_GetTexEnv(i);
        C3D_TexEnvInit(env);

        C3D_TexEnvSrc(env, C3D_RGB,
                      srcToC3D(sp.srcC[0], sp.texUnit),
                      srcToC3D(sp.srcC[1], sp.texUnit),
                      srcToC3D(sp.srcC[2], sp.texUnit));
        C3D_TexEnvSrc(env, C3D_Alpha,
                      srcToC3D(sp.srcA[0], sp.texUnit),
                      srcToC3D(sp.srcA[1], sp.texUnit),
                      srcToC3D(sp.srcA[2], sp.texUnit));

        C3D_TexEnvOpRgb(env,
                        opToC3DRgb(sp.opC[0]),
                        opToC3DRgb(sp.opC[1]),
                        opToC3DRgb(sp.opC[2]));
        C3D_TexEnvOpAlpha(env,
                          opToC3DAlpha(sp.opA[0]),
                          opToC3DAlpha(sp.opA[1]),
                          opToC3DAlpha(sp.opA[2]));

        float rgb[3];
        evalConstColorRGB(sp.constColor, frag, rgb);
        float a = evalConstAlpha(sp.constAlpha, frag);

        u8 funcC = sp.funcC;
        u8 funcA = sp.funcA;
        if (sp.dSignedC && rgb[0] <= 0.0f && rgb[1] <= 0.0f && rgb[2] <= 0.0f) {
            funcC = RF_C3D_FUNC_SUBTRACT;
            rgb[0] = -rgb[0];
            rgb[1] = -rgb[1];
            rgb[2] = -rgb[2];
        }
        if (sp.dSignedA && a <= 0.0f) {
            funcA = RF_C3D_FUNC_SUBTRACT;
            a = -a;
        }

        C3D_TexEnvFunc(env, C3D_RGB, funcToC3D(funcC));
        C3D_TexEnvFunc(env, C3D_Alpha, funcToC3D(funcA));

        C3D_TexEnvScale(env, C3D_RGB, scaleToC3D(sp.scaleC));
        C3D_TexEnvScale(env, C3D_Alpha, scaleToC3D(sp.scaleA));
        u32 color = (u32)f2b(rgb[0]) |
                    ((u32)f2b(rgb[1]) << 8) |
                    ((u32)f2b(rgb[2]) << 16) |
                    ((u32)f2b(a) << 24);
        C3D_TexEnvColor(env, color);
    }

    for (int i = n; i < RF_C3D_TEV_MAX_STAGES; i++) {
        C3D_TexEnvInit(C3D_GetTexEnv(i));
    }

    if (prog->usesPrevBuffer) {
        int rgbMask = 0;
        int alphaMask = 0;
        for (int i = 0; i < n; i++) {
            if (prog->stages[i].bufUpdateRgb) rgbMask |= (1 << i);
            if (prog->stages[i].bufUpdateAlpha) alphaMask |= (1 << i);
        }
        C3D_TexEnvBufColor(0);
        C3D_TexEnvBufUpdate(C3D_RGB, rgbMask);
        C3D_TexEnvBufUpdate(C3D_Alpha, alphaMask);
    } else {
        C3D_TexEnvBufUpdate(C3D_RGB, 0);
        C3D_TexEnvBufUpdate(C3D_Alpha, 0);
    }

    GPU_TESTFUNC func = GPU_ALWAYS;
    switch (prog->alphaTestFunc) {
        case GX_NEVER:   func = GPU_NEVER;    break;
        case GX_LESS:    func = GPU_LESS;     break;
        case GX_EQUAL:   func = GPU_EQUAL;    break;
        case GX_LEQUAL:  func = GPU_LEQUAL;   break;
        case GX_GREATER: func = GPU_GREATER;  break;
        case GX_NEQUAL:  func = GPU_NOTEQUAL; break;
        case GX_GEQUAL:  func = GPU_GEQUAL;   break;
        case GX_ALWAYS:
        default:         func = GPU_ALWAYS;   break;
    }
    C3D_AlphaTest(prog->alphaTestEnabled != 0, func, prog->alphaTestRef);
}

#endif
