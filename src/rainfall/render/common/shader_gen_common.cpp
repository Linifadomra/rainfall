#include "shader_gen_common.h"

#include <cstdarg>
#include <cstdio>

namespace rainfall::shader {

const char* swapCh(u8 chan) {
    switch (chan) {
        case GX_CH_RED:   return "r";
        case GX_CH_GREEN: return "g";
        case GX_CH_BLUE:  return "b";
        case GX_CH_ALPHA: return "a";
        default:          return "r";
    }
}

static char s_tevArgBuf[8][64];
static int  s_tevArgIdx = 0;

const char* tevArgFmt(const char* fmt, ...) {
    char* buf = s_tevArgBuf[s_tevArgIdx++ & 7];
    va_list ap; va_start(ap, fmt);
    vsnprintf(buf, 64, fmt, ap);
    va_end(ap);
    return buf;
}

bool colorArgIsUnitRange(u8 arg) {
    switch (arg) {
        case GX_CC_CPREV: case GX_CC_APREV:
        case GX_CC_C0: case GX_CC_A0:
        case GX_CC_C1: case GX_CC_A1:
        case GX_CC_C2: case GX_CC_A2:
            return false;
        default:
            return true;
    }
}

bool alphaArgIsUnitRange(u8 arg) {
    switch (arg) {
        case GX_CA_APREV: case GX_CA_A0: case GX_CA_A1: case GX_CA_A2:
            return false;
        default:
            return true;
    }
}

const char* konstColor(u8 kcSel) {
    switch (kcSel) {
        case GX_TEV_KCSEL_1:    return "RF_KCONST_0";
        case GX_TEV_KCSEL_7_8:  return "RF_KCONST_1";
        case GX_TEV_KCSEL_3_4:  return "RF_KCONST_2";
        case GX_TEV_KCSEL_5_8:  return "RF_KCONST_3";
        case GX_TEV_KCSEL_1_2:  return "RF_KCONST_4";
        case GX_TEV_KCSEL_3_8:  return "RF_KCONST_5";
        case GX_TEV_KCSEL_1_4:  return "RF_KCONST_6";
        case GX_TEV_KCSEL_1_8:  return "RF_KCONST_7";
        case GX_TEV_KCSEL_K0:   return "u_kColor[0].rgb";
        case GX_TEV_KCSEL_K1:   return "u_kColor[1].rgb";
        case GX_TEV_KCSEL_K2:   return "u_kColor[2].rgb";
        case GX_TEV_KCSEL_K3:   return "u_kColor[3].rgb";
        case GX_TEV_KCSEL_K0_R: return "u_kColor[0].rrr";
        case GX_TEV_KCSEL_K1_R: return "u_kColor[1].rrr";
        case GX_TEV_KCSEL_K2_R: return "u_kColor[2].rrr";
        case GX_TEV_KCSEL_K3_R: return "u_kColor[3].rrr";
        case GX_TEV_KCSEL_K0_G: return "u_kColor[0].ggg";
        case GX_TEV_KCSEL_K1_G: return "u_kColor[1].ggg";
        case GX_TEV_KCSEL_K2_G: return "u_kColor[2].ggg";
        case GX_TEV_KCSEL_K3_G: return "u_kColor[3].ggg";
        case GX_TEV_KCSEL_K0_B: return "u_kColor[0].bbb";
        case GX_TEV_KCSEL_K1_B: return "u_kColor[1].bbb";
        case GX_TEV_KCSEL_K2_B: return "u_kColor[2].bbb";
        case GX_TEV_KCSEL_K3_B: return "u_kColor[3].bbb";
        case GX_TEV_KCSEL_K0_A: return "u_kColor[0].aaa";
        case GX_TEV_KCSEL_K1_A: return "u_kColor[1].aaa";
        case GX_TEV_KCSEL_K2_A: return "u_kColor[2].aaa";
        case GX_TEV_KCSEL_K3_A: return "u_kColor[3].aaa";
        default:                return "RF_KCONST_0";
    }
}

const char* konstAlpha(u8 kaSel) {
    switch (kaSel) {
        case GX_TEV_KASEL_1:    return "1.0";
        case GX_TEV_KASEL_7_8:  return "0.875";
        case GX_TEV_KASEL_3_4:  return "0.75";
        case GX_TEV_KASEL_5_8:  return "0.625";
        case GX_TEV_KASEL_1_2:  return "0.5";
        case GX_TEV_KASEL_3_8:  return "0.375";
        case GX_TEV_KASEL_1_4:  return "0.25";
        case GX_TEV_KASEL_1_8:  return "0.125";
        case GX_TEV_KASEL_K0_R: return "u_kColor[0].r";
        case GX_TEV_KASEL_K1_R: return "u_kColor[1].r";
        case GX_TEV_KASEL_K2_R: return "u_kColor[2].r";
        case GX_TEV_KASEL_K3_R: return "u_kColor[3].r";
        case GX_TEV_KASEL_K0_G: return "u_kColor[0].g";
        case GX_TEV_KASEL_K1_G: return "u_kColor[1].g";
        case GX_TEV_KASEL_K2_G: return "u_kColor[2].g";
        case GX_TEV_KASEL_K3_G: return "u_kColor[3].g";
        case GX_TEV_KASEL_K0_B: return "u_kColor[0].b";
        case GX_TEV_KASEL_K1_B: return "u_kColor[1].b";
        case GX_TEV_KASEL_K2_B: return "u_kColor[2].b";
        case GX_TEV_KASEL_K3_B: return "u_kColor[3].b";
        case GX_TEV_KASEL_K0_A: return "u_kColor[0].a";
        case GX_TEV_KASEL_K1_A: return "u_kColor[1].a";
        case GX_TEV_KASEL_K2_A: return "u_kColor[2].a";
        case GX_TEV_KASEL_K3_A: return "u_kColor[3].a";
        default:                return "1.0";
    }
}

const char* tevColorArg(u8 arg, int stageIdx, const RFShaderConfig& config,
                        const RFShaderTevStageConfig& stage) {
    const auto& texSwap = config.swapTable[stage.texSwapSel & 3];
    const auto& rasSwap = config.swapTable[stage.rasSwapSel & 3];

    switch (arg) {
        case GX_CC_CPREV: return "prev.rgb";
        case GX_CC_APREV: return "prev.aaa";
        case GX_CC_C0:    return "tevReg0.rgb";
        case GX_CC_A0:    return "tevReg0.aaa";
        case GX_CC_C1:    return "tevReg1.rgb";
        case GX_CC_A1:    return "tevReg1.aaa";
        case GX_CC_C2:    return "tevReg2.rgb";
        case GX_CC_A2:    return "tevReg2.aaa";
        case GX_CC_TEXC: {
            if (stage.texMapId == GX_TEXMAP_NULL) return "RF_WHITE3";
            return tevArgFmt("texSample%d.%s%s%s", stageIdx,
                swapCh(texSwap.r), swapCh(texSwap.g), swapCh(texSwap.b));
        }
        case GX_CC_TEXA: {
            if (stage.texMapId == GX_TEXMAP_NULL) return "RF_WHITE3";
            const char* ch = swapCh(texSwap.a);
            return tevArgFmt("texSample%d.%s%s%s", stageIdx, ch, ch, ch);
        }
        case GX_CC_RASC: {
            if (stage.channelId == GX_COLOR_NULL || stage.channelId == GX_COLOR_ZERO)
                return "RF_BLACK3";
            return tevArgFmt("rasColor.%s%s%s",
                swapCh(rasSwap.r), swapCh(rasSwap.g), swapCh(rasSwap.b));
        }
        case GX_CC_RASA: {
            if (stage.channelId == GX_COLOR_NULL || stage.channelId == GX_COLOR_ZERO)
                return "RF_BLACK3";
            const char* ch = swapCh(rasSwap.a);
            return tevArgFmt("rasColor.%s%s%s", ch, ch, ch);
        }
        case GX_CC_ONE:   return "RF_WHITE3";
        case GX_CC_HALF:  return "RF_HALF3";
        case GX_CC_KONST: return konstColor(stage.kcSel);
        case GX_CC_ZERO:
        default:          return "RF_BLACK3";
    }
}

const char* tevAlphaArg(u8 arg, int stageIdx, const RFShaderConfig& config,
                        const RFShaderTevStageConfig& stage) {
    const auto& texSwap = config.swapTable[stage.texSwapSel & 3];
    const auto& rasSwap = config.swapTable[stage.rasSwapSel & 3];

    switch (arg) {
        case GX_CA_APREV: return "prev.a";
        case GX_CA_A0:    return "tevReg0.a";
        case GX_CA_A1:    return "tevReg1.a";
        case GX_CA_A2:    return "tevReg2.a";
        case GX_CA_TEXA: {
            if (stage.texMapId == GX_TEXMAP_NULL) return "1.0";
            return tevArgFmt("texSample%d.%s", stageIdx, swapCh(texSwap.a));
        }
        case GX_CA_RASA: {
            if (stage.channelId == GX_COLOR_NULL || stage.channelId == GX_COLOR_ZERO)
                return "0.0";
            return tevArgFmt("rasColor.%s", swapCh(rasSwap.a));
        }
        case GX_CA_KONST: return konstAlpha(stage.kaSel);
        case GX_CA_ZERO:
        default:          return "0.0";
    }
}

const char* tevBias(u8 bias) {
    switch (bias) {
        case GX_TB_ADDHALF: return " + 0.5";
        case GX_TB_SUBHALF: return " - 0.5";
        default:            return "";
    }
}

const char* tevScale(u8 scale) {
    switch (scale) {
        case GX_CS_SCALE_2:  return " * 2.0";
        case GX_CS_SCALE_4:  return " * 4.0";
        case GX_CS_DIVIDE_2: return " * 0.5";
        default:             return "";
    }
}

std::string stTo3x4Src(std::string src, u8 tgSrc) {
    if (tgSrc >= GX_TG_TEX0 && tgSrc <= GX_TG_TEX7) {
        size_t p = src.rfind(", 0.0, 1.0)");
        if (p != std::string::npos) src.replace(p, 11, ", 1.0, 1.0)");
    }
    return src;
}

} // namespace rainfall::shader
