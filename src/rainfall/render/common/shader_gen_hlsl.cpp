#include "rainfall/render/common/shader_gen_hlsl.h"
#include "rainfall/render/common/shader_gen_common.h"

#include "dolphin/gx.h"
#include "rainfall/render/gpu/gpu.h"

#include <stdio.h>
#include <stdarg.h>
#include <sstream>
#include <string>

static std::string stTo3x4Src(std::string src, u8 tgSrc) {
    if (tgSrc >= GX_TG_TEX0 && tgSrc <= GX_TG_TEX7) {
        size_t p = src.rfind(", 0.0, 1.0)");
        if (p != std::string::npos) src.replace(p, 11, ", 1.0, 1.0)");
    }
    return src;
}

#if PLATFORM_ANDROID || PLATFORM_IOS
#define RF_HLSL_MAX_DRAW_INSTANCES 1
#else
#define RF_HLSL_MAX_DRAW_INSTANCES RF_GPU_MAX_DRAW_INSTANCES
#endif

namespace {

static const char* hlslSwapCh(u8 chan) {
    switch (chan) {
        case GX_CH_RED:   return "r";
        case GX_CH_GREEN: return "g";
        case GX_CH_BLUE:  return "b";
        case GX_CH_ALPHA: return "a";
        default:          return "r";
    }
}

static const char* hlslKonstColor(u8 kcSel) {
    switch (kcSel) {
        case GX_TEV_KCSEL_1:    return "float3(1,1,1)";
        case GX_TEV_KCSEL_7_8:  return "float3(0.875,0.875,0.875)";
        case GX_TEV_KCSEL_3_4:  return "float3(0.75,0.75,0.75)";
        case GX_TEV_KCSEL_5_8:  return "float3(0.625,0.625,0.625)";
        case GX_TEV_KCSEL_1_2:  return "float3(0.5,0.5,0.5)";
        case GX_TEV_KCSEL_3_8:  return "float3(0.375,0.375,0.375)";
        case GX_TEV_KCSEL_1_4:  return "float3(0.25,0.25,0.25)";
        case GX_TEV_KCSEL_1_8:  return "float3(0.125,0.125,0.125)";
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
        default:                return "float3(1,1,1)";
    }
}

static const char* hlslKonstAlpha(u8 kaSel) {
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

static thread_local char s_tevArgBuf[8][64];
static thread_local int s_tevArgIdx = 0;
static const char* tevArgFmt(const char* fmt, ...) {
    char* buf = s_tevArgBuf[s_tevArgIdx++ & 7];
    va_list ap; va_start(ap, fmt);
    vsnprintf(buf, 64, fmt, ap);
    va_end(ap);
    return buf;
}

static const char* hlslTevColorArg(u8 arg, int stageIdx, const RFShaderConfig& config,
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
            if (stage.texMapId == GX_TEXMAP_NULL) return "float3(1,1,1)";
            return tevArgFmt("texSample%d.%s%s%s", stageIdx,
                hlslSwapCh(texSwap.r), hlslSwapCh(texSwap.g), hlslSwapCh(texSwap.b));
        }
        case GX_CC_TEXA: {
            if (stage.texMapId == GX_TEXMAP_NULL) return "float3(1,1,1)";
            const char* ch = hlslSwapCh(texSwap.a);
            return tevArgFmt("texSample%d.%s%s%s", stageIdx, ch, ch, ch);
        }
        case GX_CC_RASC: {
            if (stage.channelId == GX_COLOR_NULL || stage.channelId == GX_COLOR_ZERO)
                return "float3(0,0,0)";
            return tevArgFmt("rasColor.%s%s%s",
                hlslSwapCh(rasSwap.r), hlslSwapCh(rasSwap.g), hlslSwapCh(rasSwap.b));
        }
        case GX_CC_RASA: {
            if (stage.channelId == GX_COLOR_NULL || stage.channelId == GX_COLOR_ZERO)
                return "float3(0,0,0)";
            const char* ch = hlslSwapCh(rasSwap.a);
            return tevArgFmt("rasColor.%s%s%s", ch, ch, ch);
        }
        case GX_CC_ONE:   return "float3(1,1,1)";
        case GX_CC_HALF:  return "float3(0.5,0.5,0.5)";
        case GX_CC_KONST: return hlslKonstColor(stage.kcSel);
        case GX_CC_ZERO:
        default:          return "float3(0,0,0)";
    }
}

static const char* hlslTevAlphaArg(u8 arg, int stageIdx, const RFShaderConfig& config,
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
            return tevArgFmt("texSample%d.%s", stageIdx, hlslSwapCh(texSwap.a));
        }
        case GX_CA_RASA: {
            if (stage.channelId == GX_COLOR_NULL || stage.channelId == GX_COLOR_ZERO)
                return "0.0";
            return tevArgFmt("rasColor.%s", hlslSwapCh(rasSwap.a));
        }
        case GX_CA_KONST: return hlslKonstAlpha(stage.kaSel);
        case GX_CA_ZERO:
        default:          return "0.0";
    }
}

static int countTexSamplers(const RFShaderConfig& config) {
    int maxSlot = -1;
    for (int i = 0; i < config.numTevStages; i++) {
        u8 id = config.tevStages[i].texMapId;
        if (id != 0xFF && id < 8 && (int)id > maxSlot) maxSlot = id;
    }
    for (int i = 0; i < config.numIndStages; i++) {
        u8 id = config.indStages[i].texMapId;
        if (id < 8 && (int)id > maxSlot) maxSlot = id;
    }
    return maxSlot + 1;
}

static void writeTevRegular(std::ostringstream& fs, const char* d, const char* a, const char* b,
                            const char* c, u8 bias, u8 op, u8 scale) {
    const char* dBias = (bias == GX_TB_ADDHALF) ? " + 128" : (bias == GX_TB_SUBHALF) ? " - 128" : "";
    const char* scaleL = (scale == GX_CS_SCALE_2) ? " << 1" : (scale == GX_CS_SCALE_4) ? " << 2" : "";
    const char* scaleR = (scale == GX_CS_DIVIDE_2) ? " >> 1" : "";
    const char* opCh = (op == GX_TEV_SUB) ? "-" : "+";
    const char* roundBias = (scale == GX_CS_DIVIDE_2) ? "" : (op == GX_TEV_SUB) ? " + 127" : " + 128";
    fs << "((((" << d << dBias << ")" << scaleL << ") " << opCh << " (((((" << a << " << 8) + (("
       << b << " - " << a << ") * (" << c << " + (" << c << " >> 7))))" << scaleL << ")" << roundBias
       << ") >> 8))" << scaleR << ")";
}

} // namespace

std::string rfShaderGenVertexHLSL(const RFShaderConfig& config) {
    std::ostringstream vs;

    bool hasLighting = false;
    for (int i = 0; i < 4; i++) {
        if (config.colorChans[i].lightingEnabled) {
            hasLighting = true;
            break;
        }
    }

    vs << "struct Light {\n";
    vs << "    float4 pos;\n";
    vs << "    float4 dir;\n";
    vs << "    float4 color;\n";
    vs << "    float4 cosAtt;\n";
    vs << "    float4 distAtt;\n";
    vs << "};\n\n";

    vs << "cbuffer DrawUniforms : register(b0, space1) {\n";
#if RF_HLSL_MAX_DRAW_INSTANCES > 1
    vs << "    struct DrawXform {\n";
    vs << "        row_major float4x4 modelView;\n";
#if RF_GPU_MOTION_VECTORS
    vs << "        row_major float4x4 prevModelView;\n";
#endif
    vs << "        float4 normalMtx[3];\n";
    vs << "    } u_draw[" << RF_HLSL_MAX_DRAW_INSTANCES << "];\n";
#else
    vs << "    row_major float4x4 u_modelView;\n";
#if RF_GPU_MOTION_VECTORS
    vs << "    row_major float4x4 u_prevModelView;\n";
#endif
    vs << "    float4 u_normalMtx[3];\n";
#endif
    vs << "};\n\n";

    if (config.useBones) {
        vs << "cbuffer BoneUniforms : register(b2, space1) {\n";
        vs << "    row_major float4x4 u_boneMtx[" << RF_GPU_MAX_BONE_MATRICES << "];\n";
#if RF_GPU_MOTION_VECTORS
        vs << "    row_major float4x4 u_prevBoneMtx[" << RF_GPU_MAX_BONE_MATRICES << "];\n";
        vs << "    row_major float4x4 u_prevProjection;\n";
#endif
        vs << "    uint u_hasBones;\n";
        vs << "    uint _bonePad0, _bonePad1, _bonePad2;\n";
        vs << "    float4 u_boneNrmMtx[" << RF_GPU_MAX_BONE_MATRICES * 3 << "];\n";
        vs << "};\n\n";
    }

    vs << "cbuffer StateUniforms : register(b1, space1) {\n";
    vs << "    row_major float4x4 u_projection;\n";
    vs << "    row_major float4x4 u_texMtx[10];\n";
    vs << "    row_major float4x4 u_ptTexMtx[10];\n";
    vs << "    Light u_lights[8];\n";
    vs << "    float4 u_matColor[2];\n";
    vs << "    float4 u_ambColor[2];\n";
    vs << "    uint4 u_lightMask;\n";
    vs << "    float  u_time;\n";
    vs << "    float  u_resolutionX;\n";
    vs << "    float  u_resolutionY;\n";
    vs << "    float  _timePad;\n";
    vs << "};\n\n";

    vs << "struct VSInput {\n";
    vs << "    float3 position : TEXCOORD0;\n";
    vs << "    float3 normal   : TEXCOORD1;\n";
    vs << "    float4 color0   : TEXCOORD2;\n";
    vs << "    float4 color1   : TEXCOORD3;\n";
    for (int i = 0; i < 2; i++)
        vs << "    float2 tex" << i << "     : TEXCOORD" << (4 + i) << ";\n";
    vs << "    uint boneIdx    : TEXCOORD6;\n";
    vs << "    float2 tex2     : TEXCOORD7;\n";
    vs << "    uint instanceID : SV_InstanceID;\n";
    vs << "};\n\n";

    int maxTexCoordUsed = -1;
    for (int i = 0; i < config.numTevStages; i++) {
        int tcId = config.tevStages[i].texCoordId;
        if (tcId != 0xFF && tcId > maxTexCoordUsed) maxTexCoordUsed = tcId;
    }
    for (int i = 0; i < config.numIndStages; i++) {
        int tcId = config.indStages[i].texCoordId;
        if (tcId != 0xFF && tcId > maxTexCoordUsed) maxTexCoordUsed = tcId;
    }
    int numTexCoords = config.numTexGens > 0 ? config.numTexGens : 1;
    if (maxTexCoordUsed + 1 > numTexCoords) numTexCoords = maxTexCoordUsed + 1;
    if (numTexCoords > 8) numTexCoords = 8;

    const bool velocityMRT = rainfall::gpu::motionVelocityMRTEnabled() != 0;

    vs << "struct VSOutput {\n";
    vs << "    float4 position : SV_Position;\n";
    vs << "    float4 color0   : COLOR0;\n";
    vs << "    float4 color1   : COLOR1;\n";
    for (int i = 0; i < numTexCoords; i++) {
        bool is3x4 = (i < config.numTexGens && config.texGens[i].type == GX_TG_MTX3x4);
        vs << "    " << (is3x4 ? "float3" : "float2") << " texCoord" << i << " : TEXCOORD" << i << ";\n";
    }
    if (velocityMRT) {
        vs << "    float2 motionVec : TEXCOORD15;\n";
    }
    vs << "};\n\n";

    vs << "VSOutput main(VSInput input) {\n";
    vs << "    VSOutput output;\n";
    vs << "    float3 position = input.position;\n";
    vs << "    float3 normal   = input.normal;\n";
    vs << "    float4 color0   = input.color0;\n";
    vs << "    float4 color1   = input.color1;\n";
    vs << "    // INJECT_BEFORE_TRANSFORM\n";
#if RF_HLSL_MAX_DRAW_INSTANCES > 1
    vs << "    float4x4 modelView = u_draw[input.instanceID].modelView;\n";
#if RF_GPU_MOTION_VECTORS
    vs << "    float4x4 prevModelView = u_draw[input.instanceID].prevModelView;\n";
#endif
    vs << "    float4 nrmRow0 = u_draw[input.instanceID].normalMtx[0];\n";
    vs << "    float4 nrmRow1 = u_draw[input.instanceID].normalMtx[1];\n";
    vs << "    float4 nrmRow2 = u_draw[input.instanceID].normalMtx[2];\n";
#else
    vs << "    float4x4 modelView = u_modelView;\n";
#if RF_GPU_MOTION_VECTORS
    vs << "    float4x4 prevModelView = u_prevModelView;\n";
#endif
    vs << "    float4 nrmRow0 = u_normalMtx[0];\n";
    vs << "    float4 nrmRow1 = u_normalMtx[1];\n";
    vs << "    float4 nrmRow2 = u_normalMtx[2];\n";
#endif
    if (config.preTransformedPos) {
        vs << "    float4 viewPos = float4(position, 1.0);\n";
        vs << "    output.position = float4(position.xy, 1.0 - position.z, 1.0);\n\n";
    } else {
        vs << "    float4 viewPos;\n";
#if RF_GPU_MOTION_VECTORS
        vs << "    float4 prevViewPos;\n";
#endif
        if (config.useBones) {
            vs << "    if (u_hasBones != 0u) {\n";
            vs << "        viewPos = mul(u_boneMtx[input.boneIdx & 0xFFu], float4(position, 1.0));\n";
#if RF_GPU_MOTION_VECTORS
            vs << "        prevViewPos = mul(u_prevBoneMtx[input.boneIdx & 0xFFu], float4(position, 1.0));\n";
#endif
            vs << "    } else {\n";
            vs << "        viewPos = mul(modelView, float4(position, 1.0));\n";
#if RF_GPU_MOTION_VECTORS
            vs << "        prevViewPos = mul(prevModelView, float4(position, 1.0));\n";
#endif
            vs << "    }\n";
        } else {
            vs << "    viewPos = mul(modelView, float4(position, 1.0));\n";
#if RF_GPU_MOTION_VECTORS
            vs << "    prevViewPos = mul(prevModelView, float4(position, 1.0));\n";
#endif
        }
        vs << "    output.position = mul(u_projection, viewPos);\n\n";
    }

    if (hasLighting || rainfall::shader::hasNormalTexGen(&config)) {
        vs << "    float3 mvNrm;\n";
        if (config.useBones) {
            vs << "    if (u_hasBones != 0u) {\n";
            vs << "        uint nrmBase = (input.boneIdx & 0xFFu) * 3u;\n";
            vs << "        mvNrm = normalize(float3(dot(u_boneNrmMtx[nrmBase].xyz, normal), dot(u_boneNrmMtx[nrmBase + 1u].xyz, normal), dot(u_boneNrmMtx[nrmBase + 2u].xyz, normal)));\n";
            vs << "    } else {\n";
            vs << "        mvNrm = normalize(float3(dot(nrmRow0.xyz, normal), dot(nrmRow1.xyz, normal), dot(nrmRow2.xyz, normal)));\n";
            vs << "    }\n\n";
        } else {
            vs << "    mvNrm = normalize(float3(dot(nrmRow0.xyz, normal), dot(nrmRow1.xyz, normal), dot(nrmRow2.xyz, normal)));\n\n";
        }
    }

    if (hasLighting) {
        vs << "    float3 mvPos = viewPos.xyz;\n";
        for (int ch = 0; ch < 2; ch++) {
            const auto& ccColor = config.colorChans[ch * 2];
            const auto& ccAlpha = config.colorChans[ch * 2 + 1];

            std::string colVtx = (ch == 0 ? "color0" : "color1");
            std::string matIdx = std::to_string(ch);

            std::string colorMatSrc = (ccColor.matSrc == GX_SRC_VTX) ? colVtx : ("u_matColor[" + matIdx + "]");
            std::string colorAmbSrc = (ccColor.ambSrc == GX_SRC_VTX) ? colVtx : ("u_ambColor[" + matIdx + "]");
            std::string alphaMatSrc = (ccAlpha.matSrc == GX_SRC_VTX) ? (colVtx + ".a") : ("u_matColor[" + matIdx + "].a");
            std::string alphaAmbSrc = (ccAlpha.ambSrc == GX_SRC_VTX) ? (colVtx + ".a") : ("u_ambColor[" + matIdx + "].a");

            vs << "    {\n";

            auto emitLightLoop = [&](const auto& cc, const char* lightVar, bool isAlpha) {
                bool needSpot = (cc.attnFn == GX_AF_SPOT);
                bool needSpec = (cc.attnFn == GX_AF_SPEC);
                bool needDiff = (cc.diffFn == GX_DF_SIGN || cc.diffFn == GX_DF_CLAMP);
                bool needLDir = needSpot || needSpec || needDiff;

                for (int li = 0; li < 8; li++) {
                    if (!(cc.lightMask & (1 << li))) continue;
                    vs << "        {\n";
                    vs << "            Light lt = u_lights[" << li << "];\n";

                    if (needSpot) {
                        vs << "            float3 ldir = lt.pos.xyz - mvPos;\n";
                        vs << "            float dist2 = dot(ldir, ldir);\n";
                        vs << "            float dist = sqrt(dist2);\n";
                        vs << "            ldir = ldir / max(dist, 0.0001);\n";
                    } else if (needLDir) {
                        vs << "            float3 ldir = normalize(lt.pos.xyz - mvPos);\n";
                    }

                    std::string attnExpr;
                    if (needSpec) {
                        vs << "            float specAngle = (dot(mvNrm, ldir) >= 0.0) ? max(0.0, dot(mvNrm, (lt.dir.xyz / max(length(lt.dir.xyz), 1.0e-6)))) : 0.0;\n";
                        vs << "            float cosAttn = dot(lt.cosAtt.xyz, float3(1.0, specAngle, specAngle * specAngle));\n";
                        vs << "            float distAttn = dot(lt.distAtt.xyz, float3(1.0, specAngle, specAngle * specAngle));\n";
                        attnExpr = "max(0.0, cosAttn / max(distAttn, 0.0001))";
                    } else if (needSpot) {
                        vs << "            float cosine = max(0.0, dot(ldir, (lt.dir.xyz / max(length(lt.dir.xyz), 1.0e-6))));\n";
                        vs << "            float cosAttn = dot(lt.cosAtt.xyz, float3(1.0, cosine, cosine * cosine));\n";
                        vs << "            float distAttn = dot(lt.distAtt.xyz, float3(1.0, dist, dist2));\n";
                        attnExpr = "max(0.0, cosAttn / max(distAttn, 0.0001))";
                    }

                    std::string diffExpr;
                    if (cc.diffFn == GX_DF_SIGN) {
                        diffExpr = "dot(ldir, mvNrm)";
                    } else if (cc.diffFn == GX_DF_CLAMP) {
                        diffExpr = "max(0.0, dot(ldir, mvNrm))";
                    }

                    std::string factorExpr;
                    if (!attnExpr.empty() && !diffExpr.empty()) {
                        factorExpr = "(" + attnExpr + ") * (" + diffExpr + ")";
                    } else if (!attnExpr.empty()) {
                        factorExpr = attnExpr;
                    } else if (!diffExpr.empty()) {
                        factorExpr = diffExpr;
                    }

                    std::string colExpr = isAlpha ? "lt.color.a" : "lt.color.rgb";
                    if (!factorExpr.empty()) {
                        vs << "            " << lightVar << " += round((" << factorExpr << ") * (" << colExpr << " * 255.0));\n";
                    } else {
                        vs << "            " << lightVar << " += round(" << colExpr << " * 255.0);\n";
                    }
                    vs << "        }\n";
                }
            };

            if (ccColor.lightingEnabled) {
                vs << "        int3 matC = int3(round(" << colorMatSrc << ".rgb * 255.0));\n";
                vs << "        float3 lighting = round(" << colorAmbSrc << ".rgb * 255.0);\n";
                if (ccColor.lightMask != 0)
                    emitLightLoop(ccColor, "lighting", false);
                vs << "        int3 laccRGB = clamp(int3(lighting), 0, 255);\n";
                vs << "        float3 litRGB = float3((matC * (laccRGB + (laccRGB >> 7))) >> 8) * (1.0 / 255.0);\n";
            } else {
                vs << "        float3 litRGB = " << colorMatSrc << ".rgb;\n";
            }

            if (ccAlpha.lightingEnabled) {
                vs << "        int aMatC = int(round(" << alphaMatSrc << " * 255.0));\n";
                vs << "        float aLighting = round(" << alphaAmbSrc << " * 255.0);\n";
                if (ccAlpha.lightMask != 0)
                    emitLightLoop(ccAlpha, "aLighting", true);
                vs << "        int aLacc = clamp(int(aLighting), 0, 255);\n";
                vs << "        float litA = float((aMatC * (aLacc + (aLacc >> 7))) >> 8) * (1.0 / 255.0);\n";
            } else {
                vs << "        float litA = " << alphaMatSrc << ";\n";
            }

            vs << "        output.color" << ch << " = float4(litRGB, litA);\n";
            vs << "    }\n";
        }
    } else {
        for (int ch = 0; ch < 2; ch++) {
            const auto& ccColor = config.colorChans[ch * 2];
            const auto& ccAlpha = config.colorChans[ch * 2 + 1];
            std::string colVtx = (ch == 0 ? "color0" : "color1");
            std::string matIdx = std::to_string(ch);
            std::string colorSrc = (ccColor.matSrc == GX_SRC_VTX) ? (colVtx + ".rgb") : ("u_matColor[" + matIdx + "].rgb");
            std::string alphaSrc = (ccAlpha.matSrc == GX_SRC_VTX) ? (colVtx + ".a") : ("u_matColor[" + matIdx + "].a");
            vs << "    output.color" << ch << " = float4(" << colorSrc << ", " << alphaSrc << ");\n";
        }
    }
    vs << "\n";

    int numTexGensClamped = config.numTexGens > 8 ? 8 : config.numTexGens;
    for (int i = 0; i < numTexGensClamped; i++) {
        const auto& tcg = config.texGens[i];

        if (tcg.type == GX_TG_SRTG) {
            std::string colorSrc = (tcg.src == GX_TG_COLOR1) ? "output.color1" : "output.color0";
            vs << "    output.texCoord" << i << " = " << colorSrc << ".rg;\n";
            continue;
        }

        std::string src;
        switch (tcg.src) {
            case GX_TG_POS:  src = "float4(position, 1.0)"; break;
            case GX_TG_NRM:  src = "float4(mvNrm, 1.0)"; break;
            case GX_TG_TEX0: src = "float4(input.tex0, 0.0, 1.0)"; break;
            case GX_TG_TEX1: src = "float4(input.tex1, 0.0, 1.0)"; break;
            case GX_TG_TEX2: src = "float4(input.tex2, 0.0, 1.0)"; break;
            case GX_TG_TEX3: src = "float4(input.tex1, 0.0, 1.0)"; break;
            case GX_TG_TEX4: src = "float4(input.tex1, 0.0, 1.0)"; break;
            case GX_TG_TEX5: src = "float4(input.tex1, 0.0, 1.0)"; break;
            case GX_TG_TEX6: src = "float4(input.tex1, 0.0, 1.0)"; break;
            case GX_TG_TEX7: src = "float4(input.tex1, 0.0, 1.0)"; break;
            case GX_TG_COLOR0: src = "float4(output.color0.r, output.color0.g, 0.0, 1.0)"; break;
            case GX_TG_COLOR1: src = "float4(output.color1.r, output.color1.g, 0.0, 1.0)"; break;
            default:         src = "float4(input.tex0, 0.0, 1.0)"; break;
        }

        std::string coordExpr;
        int coordDim = 2;
        if (tcg.mtx == GX_IDENTITY) {
            bool need3 = (tcg.type == GX_TG_MTX3x4);

            if (tcg.src == GX_TG_POS) {
                if (need3) {
                    bool useViewPos = (tcg.postMtx != GX_PTIDENTITY) || tcg.normalize;
                    coordExpr = useViewPos ? "viewPos.xyz" : "position.xyz";
                } else {
                    coordExpr = "position.xy";
                }
            }
            else if (tcg.src == GX_TG_NRM) coordExpr = need3 ? "mvNrm.xyz" : "mvNrm.xy";
            else if (tcg.src == GX_TG_COLOR0) coordExpr = need3 ? "output.color0.rgb" : "output.color0.rg";
            else if (tcg.src == GX_TG_COLOR1) coordExpr = need3 ? "output.color1.rgb" : "output.color1.rg";
            else {
                int texIdx = tcg.src >= GX_TG_TEX0 ? tcg.src - GX_TG_TEX0 : 0;
                if (texIdx > 2) texIdx = 2;
                std::string texN = "input.tex" + std::to_string(texIdx);
                coordExpr = need3 ? "float3(" + texN + ", 1.0)" : texN;
            }
            coordDim = need3 ? 3 : 2;
        } else if ((u32)tcg.mtx < 30) {
            std::string pre;
            if (tcg.src == GX_TG_POS && !config.preTransformedPos) {
                pre = "viewPos";
            } else if (tcg.src == GX_TG_NRM) {
                pre = "mvNrm";
            } else {
                pre = "mul(modelView, " + src + ")";
            }
            if (tcg.type == GX_TG_MTX3x4) {
                coordExpr = pre + ".xyz";
                coordDim = 3;
            } else {
                coordExpr = pre + ".xy";
                coordDim = 2;
            }
        } else {
            int mtxIdx = (tcg.mtx - GX_TEXMTX0) / 3;
            if (mtxIdx >= 0 && mtxIdx < 10) {
                std::string texMtxSel = std::to_string(mtxIdx);
                if (tcg.type == GX_TG_MTX3x4) {
                    coordExpr = "mul(u_texMtx[" + texMtxSel + "], " + stTo3x4Src(src, tcg.src) + ").xyz";
                    coordDim = 3;
                } else {
                    coordExpr = "mul(u_texMtx[" + texMtxSel + "], " + src + ").xy";
                    coordDim = 2;
                }
            } else {
                int clampedI = i > 2 ? 2 : i;
                if (tcg.type == GX_TG_MTX3x4) {
                    coordExpr = "float3(input.tex" + std::to_string(clampedI) + ", 0.0)";
                    coordDim = 3;
                } else {
                    coordExpr = "input.tex" + std::to_string(clampedI);
                    coordDim = 2;
                }
            }
        }

        if (config.texMtxIdxMask & (1 << i)) {
            const bool need3 = (tcg.type == GX_TG_MTX3x4);
            std::string identity;
            if (tcg.src == GX_TG_POS) {
                bool useViewPos = (tcg.postMtx != GX_PTIDENTITY) || tcg.normalize;
                identity = need3 ? (useViewPos ? "viewPos.xyz" : "position.xyz") : "position.xy";
            } else if (tcg.src == GX_TG_NRM) {
                identity = need3 ? "normal.xyz" : "normal.xy";
            } else if (tcg.src == GX_TG_COLOR0) {
                identity = need3 ? "output.color0.rgb" : "output.color0.rg";
            } else if (tcg.src == GX_TG_COLOR1) {
                identity = need3 ? "output.color1.rgb" : "output.color1.rg";
            } else {
                int texIdx = tcg.src >= GX_TG_TEX0 ? tcg.src - GX_TG_TEX0 : 0;
                if (texIdx > 2) texIdx = 2;
                std::string texN = "input.tex" + std::to_string(texIdx);
                identity = need3 ? "float3(" + texN + ", 1.0)" : texN;
            }
            std::string idxSrc = (tcg.src == GX_TG_NRM) ? "float4(normal, 1.0)" : src;
            std::string sel = "((input.boneIdx >> " + std::to_string(RF_VTX_TEXMTX_SHIFT + 4 * i) + "u) & 0xFu)";
            std::string mat = need3
                ? "mul(u_texMtx[min(" + sel + ", 9u)], " + stTo3x4Src(idxSrc, tcg.src) + ").xyz"
                : "mul(u_texMtx[min(" + sel + ", 9u)], " + idxSrc + ").xy";
            coordExpr = "((" + sel + " == 15u) ? " + identity + " : " + mat + ")";
            coordDim = need3 ? 3 : 2;
        }

        const int postIdx = (tcg.postMtx != GX_PTIDENTITY) ? (tcg.postMtx - GX_PTTEXMTX0) / 3 : -1;
        const bool hasPost = postIdx >= 0 && postIdx < 10;
        if (hasPost || tcg.normalize) {
            vs << "    {\n";
            if (coordDim == 3) {
                vs << "        float3 preCoord = " << coordExpr << ";\n";
            } else {
                vs << "        float3 preCoord = float3(" << coordExpr << ", 1.0);\n";
            }
            if (tcg.normalize) {
                vs << "        preCoord = normalize(preCoord);\n";
            }
            std::string swiz = (tcg.type == GX_TG_MTX3x4) ? ".xyz" : ".xy";
            if (hasPost) {
                vs << "        output.texCoord" << i << " = mul(u_ptTexMtx[" << postIdx << "], float4(preCoord, 1.0))" << swiz << ";\n";
            } else {
                vs << "        output.texCoord" << i << " = preCoord" << swiz << ";\n";
            }
            vs << "    }\n";
        } else {
            vs << "    output.texCoord" << i << " = " << coordExpr << ";\n";
        }
    }

    for (int i = numTexGensClamped; i < numTexCoords; i++) {
        vs << "    output.texCoord" << i << " = input.tex" << (i > 1 ? 1 : i) << ";\n";
    }
    if (config.numTexGens == 0 && numTexCoords <= 1) {
        vs << "    output.texCoord0 = input.tex0;\n";
    }
    if (velocityMRT) {
        if (config.preTransformedPos) {
            vs << "    output.motionVec = float2(0.0, 0.0);\n";
        } else {
            vs << "    {\n";
            vs << "        float4 prevClip = mul(u_prevProjection, prevViewPos);\n";
            vs << "        float2 currNdc = output.position.xy / max(output.position.w, 1e-5);\n";
            vs << "        float2 prevNdc = prevClip.xy / max(prevClip.w, 1e-5);\n";
            vs << "        float2 currUv = float2(currNdc.x * 0.5 + 0.5, 0.5 - currNdc.y * 0.5);\n";
            vs << "        float2 prevUv = float2(prevNdc.x * 0.5 + 0.5, 0.5 - prevNdc.y * 0.5);\n";
            vs << "        output.motionVec = (prevUv - currUv) * float2(u_resolutionX, u_resolutionY);\n";
            vs << "    }\n";
        }
    }
    vs << "    return output;\n";
    vs << "}\n";

    return vs.str();
}

std::string rfShaderGenFragmentHLSL(const RFShaderConfig& config, int* outNumSamplers) {
    std::ostringstream fs;

    fs << "cbuffer FSUniforms : register(b0, space3) {\n";
    fs << "    float4 u_tevReg[4];\n";
    fs << "    float4 u_kColor[4];\n";
    fs << "    float4 u_matColor[2];\n";
    fs << "    float4 u_ambColor[2];\n";
    fs << "    float4 u_fogColor;\n";
    fs << "    float4 u_fogParams;\n";
    fs << "    float4 u_indTexMtx[3];\n";
    fs << "    float4 u_indTexMtxScale[3];\n";
    fs << "    float4 u_texCoordManual;\n";
    fs << "    float4 u_texSize[8];\n";
    fs << "    float  u_time;\n";
    fs << "    float3 _timePad;\n";
    fs << "    float4 u_texCoordScale[8];\n";
    fs << "    float4 u_fogRangeK[3];\n";
    fs << "};\n\n";

    if (config.texIndexedSampling != 0) {
        fs << "cbuffer FSPaletteUniforms : register(b1, space3) {\n";
        fs << "    float4 u_palette[256];\n";
        fs << "};\n\n";
    }

    int numSamplers = countTexSamplers(config);
    if (outNumSamplers) *outNumSamplers = numSamplers;
        for (int i = 0; i < numSamplers; i++) {
            fs << "Texture2D tex" << i << " : register(t" << i << ", space2);\n";
            fs << "SamplerState samp" << i << " : register(s" << i << ", space2);\n";
        }
    if (numSamplers > 0) fs << "\n";

    fs << "struct PSInput {\n";
    fs << "    float4 position : SV_Position;\n";
    fs << "    float4 color0   : COLOR0;\n";
    fs << "    float4 color1   : COLOR1;\n";
    int maxTexCoordUsedFS = -1;
    for (int i = 0; i < config.numTevStages; i++) {
        int tcId = config.tevStages[i].texCoordId;
        if (tcId != 0xFF && tcId > maxTexCoordUsedFS) maxTexCoordUsedFS = tcId;
    }
    for (int i = 0; i < config.numIndStages; i++) {
        int tcId = config.indStages[i].texCoordId;
        if (tcId != 0xFF && tcId > maxTexCoordUsedFS) maxTexCoordUsedFS = tcId;
    }
    int numTexCoords = config.numTexGens > 0 ? config.numTexGens : 1;
    if (maxTexCoordUsedFS + 1 > numTexCoords) numTexCoords = maxTexCoordUsedFS + 1;
    if (numTexCoords > 8) numTexCoords = 8;
    for (int i = 0; i < numTexCoords; i++) {
        bool is3x4 = (i < config.numTexGens && config.texGens[i].type == GX_TG_MTX3x4);
        fs << "    " << (is3x4 ? "float3" : "float2") << " texCoord" << i << " : TEXCOORD" << i << ";\n";
    }
    const bool velocityMRT = rainfall::gpu::motionVelocityMRTEnabled() != 0;
    if (velocityMRT) {
        fs << "    float2 motionVec : TEXCOORD15;\n";
    }
    fs << "};\n\n";

    fs << "float tev_overflow(float v) { return float(int(round(v * 255.0)) & 255) / 255.0; }\n";
    fs << "float3 tev_overflow3(float3 v) { return float3(tev_overflow(v.r), tev_overflow(v.g), tev_overflow(v.b)); }\n\n";
    if (config.zTexOp != GX_ZT_DISABLE) {
        fs << "float rfDecodeZTex(float4 sample, uint fmt) {\n";
        fs << "    if (fmt == " << (int)GX_TF_Z8 << ") {\n";
        fs << "        return floor(sample.a * 255.0 + 0.5) / 16777215.0;\n";
        fs << "    }\n";
        fs << "    if (fmt == " << (int)GX_TF_Z24X8 << ") {\n";
        fs << "        float z24 = floor(sample.r * 255.0 + 0.5) * 65536.0\n";
        fs << "                  + floor(sample.g * 255.0 + 0.5) * 256.0\n";
        fs << "                  + floor(sample.b * 255.0 + 0.5);\n";
        fs << "        return z24 / 16777215.0;\n";
        fs << "    }\n";
        fs << "    float z16 = floor(sample.a * 255.0 + 0.5) * 256.0 + floor(sample.r * 255.0 + 0.5);\n";
        fs << "    return z16 / 16777215.0;\n";
        fs << "}\n";
        fs << "static float rfZTexDepth;\n";
        fs << "float4 rfApplyZTexture(float4 texSample, float fragZ, uint zOp, uint zFmt, float zBias) {\n";
        fs << "    if (zOp == " << (int)GX_ZT_DISABLE << ") return texSample;\n";
        fs << "    float texZ = rfDecodeZTex(texSample, zFmt) + zBias / 16777215.0;\n";
        fs << "    if (zOp == " << (int)GX_ZT_REPLACE << ") {\n";
        fs << "        rfZTexDepth = saturate(texZ);\n";
        fs << "    } else if (zOp == " << (int)GX_ZT_ADD << ") {\n";
        fs << "        rfZTexDepth = saturate(fragZ + texZ);\n";
        fs << "    }\n";
        fs << "    return texSample;\n";
        fs << "}\n\n";
    }
    const bool zTexDepth = (config.zTexOp != GX_ZT_DISABLE);
    if (velocityMRT || zTexDepth) {
        fs << "struct PSOutput {\n";
        fs << "    float4 color : SV_Target0;\n";
        if (velocityMRT) {
            fs << "    float4 velocity : SV_Target1;\n";
        }
        if (zTexDepth) {
            fs << "    float depth : SV_Depth;\n";
        }
        fs << "};\n";
        fs << "PSOutput main(PSInput input) {\n";
    } else {
        fs << "float4 main(PSInput input) : SV_Target0 {\n";
    }
    fs << "    float fragZ = 1.0 - input.position.z;\n";
    if (zTexDepth) {
        fs << "    rfZTexDepth = fragZ;\n";
    }
    for (int i = 0; i < numTexCoords; i++) {
        bool is3x4 = (i < config.numTexGens && config.texGens[i].type == GX_TG_MTX3x4);
        if (is3x4) {
            fs << "    float2 texUV" << i << " = input.texCoord" << i << ".xy / input.texCoord" << i << ".zz;\n";
        } else {
            fs << "    float2 texUV" << i << " = input.texCoord" << i << ";\n";
        }
    }
    fs << "    float4 prev = u_tevReg[0];\n";
    fs << "    float4 tevReg0 = u_tevReg[1];\n";
    fs << "    float4 tevReg1 = u_tevReg[2];\n";
    fs << "    float4 tevReg2 = u_tevReg[3];\n";
    fs << "    float4 rasColor = input.color0;\n";
    if (config.numIndStages > 0) {
        fs << "    float2 indPrevOffset = float2(0.0, 0.0);\n";
    }
    fs << "    // INJECT_BEFORE_TEV\n\n";

    for (int stageIdx = 0; stageIdx < config.numTevStages; stageIdx++) {
        const auto& stage = config.tevStages[stageIdx];

        fs << "    {\n";

        if (stage.channelId == GX_COLOR0A0 || stage.channelId == GX_COLOR0)
            fs << "        rasColor = input.color0;\n";
        else if (stage.channelId == GX_COLOR1A1 || stage.channelId == GX_COLOR1)
            fs << "        rasColor = input.color1;\n";

        bool hasIndirect = (config.numIndStages > 0) &&
                           ((stage.indTexMtxId != GX_ITM_OFF) || stage.indTexAddPrev);
        bool indOffsetGenerated = false;
        if (hasIndirect) {
            bool regTexValid = (stage.texMapId != 0xFF && stage.texMapId < 8 &&
                                (int)stage.texMapId < numSamplers);
            fs << "        float2 indDims = float2(1.0, 1.0);\n";
            if (regTexValid) {
                fs << "        { uint __iw, __ih; tex" << (int)stage.texMapId
                   << ".GetDimensions(__iw, __ih); indDims = float2(__iw, __ih); }\n";
            }
            if (stage.indTexMtxId == GX_ITM_OFF && stage.indTexAddPrev) {
                indOffsetGenerated = true;
                fs << "        float2 indTexelCoord = indPrevOffset;\n";
                fs << "        float2 indOffset = indTexelCoord / max(indDims, float2(1.0, 1.0));\n";
            } else {
                int indStageIdx = stage.indTexStage;
                if (indStageIdx < config.numIndStages) {
                    int indTexMap = config.indStages[indStageIdx].texMapId;
                    int indTexCoord = config.indStages[indStageIdx].texCoordId;
                    if (indTexMap < 8 && (int)indTexMap < numSamplers && indTexCoord < numTexCoords) {
                        indOffsetGenerated = true;
                        int tcIdx = (stage.texCoordId < numTexCoords) ? stage.texCoordId : 0;
                        int indScaleS = 1 << (config.indStages[indStageIdx].scaleS & 7);
                        int indScaleT = 1 << (config.indStages[indStageIdx].scaleT & 7);

                        fs << "        float2 indMapDims = float2(1.0, 1.0);\n";
                        fs << "        { uint __mw, __mh; tex" << indTexMap
                           << ".GetDimensions(__mw, __mh); indMapDims = float2(__mw, __mh); }\n";
                        fs << "        float2 indScaledTC;\n";
                        if (tcIdx == 0) {
                            fs << "        if (u_texCoordManual.x > 0.5) {\n";
                            fs << "            indScaledTC = texUV" << tcIdx << " * u_texCoordManual.yz;\n";
                            fs << "            indScaledTC += float2(fmod(u_texCoordManual.w, 2.0), "
                                  "floor(u_texCoordManual.w / 2.0)) * 0.5;\n";
                            fs << "        } else\n";
                            fs << "            indScaledTC = texUV" << tcIdx << " * indDims;\n";
                        } else {
                            fs << "        indScaledTC = texUV" << tcIdx << " * indDims;\n";
                        }
                        fs << "        float2 indMapTC;\n";
                        if (indTexCoord == 0) {
                            fs << "        if (u_texCoordManual.x > 0.5) {\n";
                            fs << "            indMapTC = texUV" << indTexCoord << " * u_texCoordManual.yz;\n";
                            fs << "            indMapTC += float2(fmod(u_texCoordManual.w, 2.0), "
                                  "floor(u_texCoordManual.w / 2.0)) * 0.5;\n";
                            fs << "        } else\n";
                            fs << "            indMapTC = texUV" << indTexCoord << " * indMapDims;\n";
                        } else {
                            fs << "        indMapTC = texUV" << indTexCoord << " * indMapDims;\n";
                        }
                        fs << "        float2 indMapUV = indMapTC / float2(" << indScaleS << ".0, " << indScaleT
                           << ".0) / max(indMapDims, float2(1.0, 1.0));\n";

                        fs << "        float3 indTexVal = 255.0 * tex" << indTexMap
                           << ".Sample(samp" << indTexMap << ", indMapUV).abg;\n";

                        int formatShift = 0;
                        switch (stage.indTexFormat) {
                            case GX_ITF_8: formatShift = 0; break;
                            case GX_ITF_5: formatShift = 3; break;
                            case GX_ITF_4: formatShift = 4; break;
                            case GX_ITF_3: formatShift = 5; break;
                        }
                        if (formatShift > 0) {
                            float divisor = (float)(1 << formatShift);
                            fs << "        indTexVal = floor(indTexVal / " << divisor << ".0);\n";
                        }

                        const char* indBiasVal = (stage.indTexFormat == GX_ITF_8) ? "-128.0" : "1.0";
                        fs << "        float3 indBias = float3(0.0, 0.0, 0.0);\n";
                        if (stage.indTexBiasSel & 1) fs << "        indBias.x = " << indBiasVal << ";\n";
                        if (stage.indTexBiasSel & 2) fs << "        indBias.y = " << indBiasVal << ";\n";
                        if (stage.indTexBiasSel & 4) fs << "        indBias.z = " << indBiasVal << ";\n";
                        fs << "        float3 indCoord = indTexVal + indBias;\n";
                        fs << "        float2 indBase = indScaledTC;\n";

                        int mtxId = stage.indTexMtxId;
                        if (mtxId >= GX_ITM_0 && mtxId <= GX_ITM_2) {
                            int idx = mtxId - GX_ITM_0;
                            fs << "        float indScale = u_indTexMtxScale[" << idx << "].w;\n";
                            fs << "        float2 indMtxOffset = float2(\n";
                            fs << "            dot(u_indTexMtx[" << idx << "].xyz, indCoord),\n";
                            fs << "            dot(u_indTexMtxScale[" << idx << "].xyz, indCoord)\n";
                            fs << "        ) * indScale;\n";
                            fs << "        indMtxOffset = floor(indMtxOffset * 128.0) / 128.0;\n";
                        } else if (mtxId >= GX_ITM_S0 && mtxId <= GX_ITM_S2) {
                            int idx = mtxId - GX_ITM_S0;
                            fs << "        float indScale = u_indTexMtxScale[" << idx << "].w;\n";
                            fs << "        float2 indMtxOffset = indBase * indCoord.x * indScale / 256.0;\n";
                        } else if (mtxId >= GX_ITM_T0 && mtxId <= GX_ITM_T2) {
                            int idx = mtxId - GX_ITM_T0;
                            fs << "        float indScale = u_indTexMtxScale[" << idx << "].w;\n";
                            fs << "        float2 indMtxOffset = indBase * indCoord.y * indScale / 256.0;\n";
                        } else {
                            fs << "        float2 indMtxOffset = indCoord.xy;\n";
                        }

                        auto emitWrapHLSL = [&](const char* comp, u8 wrap) {
                            switch (wrap) {
                                case GX_ITW_256: fs << "        indBase." << comp << " = fmod(indBase." << comp << ", 256.0);\n"; break;
                                case GX_ITW_128: fs << "        indBase." << comp << " = fmod(indBase." << comp << ", 128.0);\n"; break;
                                case GX_ITW_64:  fs << "        indBase." << comp << " = fmod(indBase." << comp << ", 64.0);\n"; break;
                                case GX_ITW_32:  fs << "        indBase." << comp << " = fmod(indBase." << comp << ", 32.0);\n"; break;
                                case GX_ITW_16:  fs << "        indBase." << comp << " = fmod(indBase." << comp << ", 16.0);\n"; break;
                                case GX_ITW_0:   fs << "        indBase." << comp << " = 0.0;\n"; break;
                                default: break;
                            }
                        };
                        emitWrapHLSL("x", stage.indTexWrapS);
                        emitWrapHLSL("y", stage.indTexWrapT);
                        fs << "        float2 indTexelCoord = indBase + indMtxOffset;\n";

                        if (stage.indTexAddPrev) {
                            fs << "        indTexelCoord += indPrevOffset;\n";
                        }

                        fs << "        indPrevOffset = indTexelCoord;\n";
                        fs << "        float2 indOffset = indTexelCoord / max(indDims, float2(1.0, 1.0));\n";
                    }
                }
            }
        }

        if (stage.texMapId != 0xFF && stage.texMapId < 8 && (int)stage.texMapId < numSamplers) {
            int tcId = (stage.texCoordId < numTexCoords) ? stage.texCoordId : 0;
            bool indexedSamp = ((config.texIndexedSampling >> stage.texMapId) & 1) != 0;
            std::string uvName = "texUV" + std::to_string(tcId);
            if ((config.texCoordManualMask >> tcId) & 1) {
                uvName = "scUV" + std::to_string(stageIdx);
                fs << "        float2 " << uvName << " = texUV" << tcId << ";\n";
                fs << "        { uint __sw, __sh; tex" << (int)stage.texMapId << ".GetDimensions(__sw, __sh); " << uvName
                   << " = texUV" << tcId << " * (u_texCoordScale[" << tcId << "].yz / float2(__sw, __sh)); }\n";
            }
            if (!indOffsetGenerated) {
                const std::string quantUV = "qUV" + std::to_string(stageIdx);
                fs << "        float2 " << quantUV << ";\n";
                fs << "        { uint __qw, __qh; tex" << (int)stage.texMapId << ".GetDimensions(__qw, __qh); "
                   << "float2 __qs = float2(__qw, __qh) * 128.0; " << quantUV << " = trunc(" << uvName
                   << " * __qs) / __qs; }\n";
                uvName = quantUV;
            }
            if (indexedSamp) {
                if (indOffsetGenerated) {
                    fs << "        float __idxR" << stageIdx << " = tex" << (int)stage.texMapId
                       << ".SampleBias(samp" << (int)stage.texMapId << ", indOffset, u_texSize[" << (int)stage.texMapId << "].z).r;\n";
                } else {
                    fs << "        float __idxR" << stageIdx << " = tex" << (int)stage.texMapId
                       << ".SampleBias(samp" << (int)stage.texMapId << ", " << uvName << ", u_texSize[" << (int)stage.texMapId << "].z).r;\n";
                }
                fs << "        int __palIdx" << stageIdx << " = clamp(int(__idxR" << stageIdx << " * 255.0 + 0.5), 0, 255);\n";
                fs << "        float4 texSample" << stageIdx << " = u_palette[__palIdx" << stageIdx << "];\n";
            } else if (indOffsetGenerated) {
                fs << "        float4 texSample" << stageIdx << " = tex" << (int)stage.texMapId
                   << ".SampleBias(samp" << (int)stage.texMapId << ", indOffset, u_texSize[" << (int)stage.texMapId << "].z);\n";
            } else {
                fs << "        float4 texSample" << stageIdx << " = tex" << (int)stage.texMapId
                   << ".SampleBias(samp" << (int)stage.texMapId << ", " << uvName << ", u_texSize[" << (int)stage.texMapId << "].z);\n";
            }
            if (((config.texEfbLuma | config.texEfbLumaAlpha) >> stage.texMapId) & 1) {
                const bool keepAlpha = ((config.texEfbLumaAlpha >> stage.texMapId) & 1) != 0;
                const bool quant4 = ((config.texEfbLuma4 >> stage.texMapId) & 1) != 0;
                const std::string t = "texSample" + std::to_string(stageIdx);
                const std::string y = "efbLuma" + std::to_string(stageIdx);
                fs << "        float " << y << " = dot(" << t
                   << ".rgb, float3(66.0, 129.0, 25.0)) / 256.0 + 16.0 / 255.0;\n";
                if (quant4) {
                    fs << "        " << y << " = floor(floor(" << y << " * 255.0 + 0.5) / 16.0) * 17.0 / 255.0;\n";
                    if (keepAlpha)
                        fs << "        " << t << ".a = floor(floor(" << t
                           << ".a * 255.0 + 0.5) / 16.0) * 17.0 / 255.0;\n";
                }
                fs << "        " << t << " = float4(" << y << ".xxx, " << (keepAlpha ? t + ".a" : y) << ");\n";
            }
            if (config.zTexOp != GX_ZT_DISABLE) {
                fs << "        texSample" << stageIdx << " = rfApplyZTexture(texSample" << stageIdx
                   << ", fragZ, " << (int)config.zTexOp << "u, " << (int)config.zTexFmt << "u, "
                   << config.zTexBias << ".0);\n";
            }
        } else {
            fs << "        float4 texSample" << stageIdx << " = float4(1,1,1,1);\n";
        }
        const char* cA = hlslTevColorArg(stage.color.a, stageIdx, config, stage);
        const char* cB = hlslTevColorArg(stage.color.b, stageIdx, config, stage);
        const char* cC = hlslTevColorArg(stage.color.c, stageIdx, config, stage);
        const char* cD = hlslTevColorArg(stage.color.d, stageIdx, config, stage);

        fs << "        float3 cA = " << cA << ";\n";
        fs << "        float3 cB = " << cB << ";\n";
        fs << "        float3 cC = " << cC << ";\n";
        fs << "        float3 cD = " << cD << ";\n";

        const char* colorOut;
        switch (stage.color.outReg) {
            case GX_TEVPREV: colorOut = "prev.rgb"; break;
            case GX_TEVREG0: colorOut = "tevReg0.rgb"; break;
            case GX_TEVREG1: colorOut = "tevReg1.rgb"; break;
            case GX_TEVREG2: colorOut = "tevReg2.rgb"; break;
            default:         colorOut = "prev.rgb"; break;
        }

        bool isColorComp = (stage.color.op >= GX_TEV_COMP_R8_GT);
        if (isColorComp) {
            switch (stage.color.op) {
                case GX_TEV_COMP_R8_GT:
                    fs << "        float3 colorResult = cD + ((floor(cA.r * 255.0 + 0.5) > floor(cB.r * 255.0 + 0.5)) ? cC : float3(0,0,0));\n"; break;
                case GX_TEV_COMP_R8_EQ:
                    fs << "        float3 colorResult = cD + ((floor(cA.r * 255.0 + 0.5) == floor(cB.r * 255.0 + 0.5)) ? cC : float3(0,0,0));\n"; break;
                case GX_TEV_COMP_GR16_GT:
                    fs << "        float3 colorResult = cD + ((cA.r * 255.0 + cA.g > cB.r * 255.0 + cB.g) ? cC : float3(0,0,0));\n"; break;
                case GX_TEV_COMP_GR16_EQ:
                    fs << "        float3 colorResult = cD + ((floor(cA.r * 255.0 + 0.5) == floor(cB.r * 255.0 + 0.5) && floor(cA.g * 255.0 + 0.5) == floor(cB.g * 255.0 + 0.5)) ? cC : float3(0,0,0));\n"; break;
                case GX_TEV_COMP_BGR24_GT:
                    fs << "        float3 colorResult = cD + ((cA.r * 65536.0 + cA.g * 256.0 + cA.b > cB.r * 65536.0 + cB.g * 256.0 + cB.b) ? cC : float3(0,0,0));\n"; break;
                case GX_TEV_COMP_BGR24_EQ:
                    fs << "        float3 colorResult = cD + ((floor(cA.r * 255.0 + 0.5) == floor(cB.r * 255.0 + 0.5) && floor(cA.g * 255.0 + 0.5) == floor(cB.g * 255.0 + 0.5) && floor(cA.b * 255.0 + 0.5) == floor(cB.b * 255.0 + 0.5)) ? cC : float3(0,0,0));\n"; break;
                case GX_TEV_COMP_RGB8_GT:
                    fs << "        float3 colorResult = cD + float3((cA.r > cB.r) ? cC.r : 0.0, (cA.g > cB.g) ? cC.g : 0.0, (cA.b > cB.b) ? cC.b : 0.0);\n"; break;
                case GX_TEV_COMP_RGB8_EQ:
                    fs << "        float3 colorResult = cD + float3((floor(cA.r * 255.0 + 0.5) == floor(cB.r * 255.0 + 0.5)) ? cC.r : 0.0, (floor(cA.g * 255.0 + 0.5) == floor(cB.g * 255.0 + 0.5)) ? cC.g : 0.0, (floor(cA.b * 255.0 + 0.5) == floor(cB.b * 255.0 + 0.5)) ? cC.b : 0.0);\n"; break;
                default:
                    fs << "        float3 colorResult = cD;\n"; break;
            }
            if (stage.color.clamp)
                fs << "        " << colorOut << " = clamp(colorResult, 0.0, 1.0);\n";
            else
                fs << "        " << colorOut << " = clamp(colorResult, -1024.0 / 255.0, 1023.0 / 255.0);\n";
        } else {
            fs << "        int3 iA = int3(round(cA * 255.0)) & 255;\n";
            fs << "        int3 iB = int3(round(cB * 255.0)) & 255;\n";
            fs << "        int3 iC = int3(round(cC * 255.0)) & 255;\n";
            fs << "        int3 iD = int3(round(cD * 255.0));\n";
            fs << "        int3 colorResult = ";
            writeTevRegular(fs, "iD", "iA", "iB", "iC", stage.color.bias, stage.color.op, stage.color.scale);
            fs << ";\n";
            if (stage.color.clamp)
                fs << "        " << colorOut << " = float3(clamp(colorResult, 0, 255)) / 255.0;\n";
            else
                fs << "        " << colorOut << " = float3(clamp(colorResult, -1024, 1023)) / 255.0;\n";
        }

        const char* aA = hlslTevAlphaArg(stage.alpha.a, stageIdx, config, stage);
        const char* aB = hlslTevAlphaArg(stage.alpha.b, stageIdx, config, stage);
        const char* aC = hlslTevAlphaArg(stage.alpha.c, stageIdx, config, stage);
        const char* aD = hlslTevAlphaArg(stage.alpha.d, stageIdx, config, stage);

        fs << "        float aA = " << aA << ";\n";
        fs << "        float aB = " << aB << ";\n";
        fs << "        float aC = " << aC << ";\n";
        fs << "        float aD = " << aD << ";\n";

        const char* alphaOut;
        switch (stage.alpha.outReg) {
            case GX_TEVPREV: alphaOut = "prev.a"; break;
            case GX_TEVREG0: alphaOut = "tevReg0.a"; break;
            case GX_TEVREG1: alphaOut = "tevReg1.a"; break;
            case GX_TEVREG2: alphaOut = "tevReg2.a"; break;
            default:         alphaOut = "prev.a"; break;
        }

        bool isAlphaComp = (stage.alpha.op >= GX_TEV_COMP_R8_GT);
        if (isAlphaComp) {
            switch (stage.alpha.op) {
                case GX_TEV_COMP_R8_GT: case GX_TEV_COMP_GR16_GT:
                case GX_TEV_COMP_BGR24_GT: case GX_TEV_COMP_RGB8_GT:
                    fs << "        float alphaResult = aD + ((floor(aA * 255.0 + 0.5) > floor(aB * 255.0 + 0.5)) ? aC : 0.0);\n"; break;
                case GX_TEV_COMP_R8_EQ: case GX_TEV_COMP_GR16_EQ:
                case GX_TEV_COMP_BGR24_EQ: case GX_TEV_COMP_RGB8_EQ:
                    fs << "        float alphaResult = aD + ((floor(aA * 255.0 + 0.5) == floor(aB * 255.0 + 0.5)) ? aC : 0.0);\n"; break;
                default:
                    fs << "        float alphaResult = aD;\n"; break;
            }
            if (stage.alpha.clamp)
                fs << "        " << alphaOut << " = clamp(alphaResult, 0.0, 1.0);\n";
            else
                fs << "        " << alphaOut << " = clamp(alphaResult, -1024.0 / 255.0, 1023.0 / 255.0);\n";
        } else {
            fs << "        int iAa = int(round(aA * 255.0)) & 255;\n";
            fs << "        int iAb = int(round(aB * 255.0)) & 255;\n";
            fs << "        int iAc = int(round(aC * 255.0)) & 255;\n";
            fs << "        int iAd = int(round(aD * 255.0));\n";
            fs << "        int alphaResult = ";
            writeTevRegular(fs, "iAd", "iAa", "iAb", "iAc", stage.alpha.bias, stage.alpha.op, stage.alpha.scale);
            fs << ";\n";
            if (stage.alpha.clamp)
                fs << "        " << alphaOut << " = float(clamp(alphaResult, 0, 255)) / 255.0;\n";
            else
                fs << "        " << alphaOut << " = float(clamp(alphaResult, -1024, 1023)) / 255.0;\n";
        }

        fs << "    }\n\n";
    }

    if (config.numTevStages > 0) {
        const auto& lastStage = config.tevStages[config.numTevStages - 1];
        if (lastStage.color.outReg != GX_TEVPREV) {
            const char* regName[] = {"prev", "tevReg0", "tevReg1", "tevReg2"};
            if (lastStage.color.outReg < 4)
                fs << "    prev.rgb = " << regName[lastStage.color.outReg] << ".rgb;\n";
        }
        if (lastStage.alpha.outReg != GX_TEVPREV) {
            const char* regName[] = {"prev", "tevReg0", "tevReg1", "tevReg2"};
            if (lastStage.alpha.outReg < 4)
                fs << "    prev.a = " << regName[lastStage.alpha.outReg] << ".a;\n";
        }
        if (!lastStage.color.clamp)
            fs << "    prev.rgb = tev_overflow3(prev.rgb);\n";
        if (!lastStage.alpha.clamp)
            fs << "    prev.a = tev_overflow(prev.a);\n";
    }

    if (config.alphaCompareEnabled) {
        fs << "    int alphaRef = int(round(prev.a * 255.0));\n";
        auto genComp = [](u8 comp, u8 ref) -> std::string {
            std::ostringstream ss;
            switch (comp) {
                case GX_NEVER:   ss << "false"; break;
                case GX_LESS:    ss << "(alphaRef < " << (int)ref << ")"; break;
                case GX_EQUAL:   ss << "(alphaRef == " << (int)ref << ")"; break;
                case GX_LEQUAL:  ss << "(alphaRef <= " << (int)ref << ")"; break;
                case GX_GREATER: ss << "(alphaRef > " << (int)ref << ")"; break;
                case GX_NEQUAL:  ss << "(alphaRef != " << (int)ref << ")"; break;
                case GX_GEQUAL:  ss << "(alphaRef >= " << (int)ref << ")"; break;
                case GX_ALWAYS:  ss << "true"; break;
                default:         ss << "true"; break;
            }
            return ss.str();
        };

        std::string c0 = genComp(config.alphaCompare.comp0, config.alphaCompare.ref0);
        std::string c1 = genComp(config.alphaCompare.comp1, config.alphaCompare.ref1);

        fs << "    bool alphaPass;\n";
        switch (config.alphaCompare.op) {
            case GX_AOP_AND:  fs << "    alphaPass = " << c0 << " && " << c1 << ";\n"; break;
            case GX_AOP_OR:   fs << "    alphaPass = " << c0 << " || " << c1 << ";\n"; break;
            case GX_AOP_XOR:  fs << "    alphaPass = (" << c0 << " != " << c1 << ");\n"; break;
            case GX_AOP_XNOR: fs << "    alphaPass = (" << c0 << " == " << c1 << ");\n"; break;
            default:          fs << "    alphaPass = true;\n"; break;
        }
        fs << "    if (!alphaPass) discard;\n\n";
    }

    fs << "    // INJECT_BEFORE_FOG\n";
    if (config.fogType != GX_FOG_NONE) {
        if (config.fogType & 8)
            fs << "    float fogZe = u_fogParams.x * fragZ;\n";
        else
            fs << "    float fogZe = u_fogParams.x / (u_fogParams.y - fragZ);\n";
        if (config.fogRangeAdj)
            rfShaderGenEmitFogRangeAdj(fs, RFShaderDialect::HLSL, "input.position.x");
        fs << "    float fogF = clamp(fogZe - u_fogParams.z, 0.0, 1.0);\n";
        switch (config.fogType) {
            case GX_FOG_PERSP_LIN: case GX_FOG_ORTHO_LIN:
                fs << "    float fogZ = fogF;\n"; break;
            case GX_FOG_PERSP_EXP: case GX_FOG_ORTHO_EXP:
                fs << "    float fogZ = 1.0 - exp2(-8.0 * fogF);\n"; break;
            case GX_FOG_PERSP_EXP2: case GX_FOG_ORTHO_EXP2:
                fs << "    float fogZ = 1.0 - exp2(-8.0 * fogF * fogF);\n"; break;
            case GX_FOG_PERSP_REVEXP: case GX_FOG_ORTHO_REVEXP:
                fs << "    float fogZ = exp2(-8.0 * (1.0 - fogF));\n"; break;
            case GX_FOG_PERSP_REVEXP2: case GX_FOG_ORTHO_REVEXP2:
                fs << "    float fogZ; { float fogRevF = 1.0 - fogF; fogZ = exp2(-8.0 * fogRevF * fogRevF); }\n"; break;
            default:
                fs << "    float fogZ = fogF;\n"; break;
        }
        fs << "    prev.rgb = lerp(prev.rgb, u_fogColor.rgb, clamp(fogZ, 0.0, 1.0));\n\n";
    }

    if (config.dstAlphaEnabled) {
        fs << "    prev.a = " << (config.dstAlphaValue / 255.0f) << ";\n";
    }

    rfShaderGenEmitPixelFmt(fs, RFShaderDialect::HLSL, config.pixelFmt);

    fs << "    // INJECT_BEFORE_RETURN\n";
    if (velocityMRT || zTexDepth) {
        fs << "    PSOutput o;\n";
        fs << "    o.color = prev;\n";
        if (velocityMRT) {
            fs << "    o.velocity = float4(input.motionVec, 0.0, 0.0);\n";
        }
        if (zTexDepth) {
            fs << "    o.depth = 1.0 - rfZTexDepth;\n";
        }
        fs << "    return o;\n";
    } else {
        fs << "    return prev;\n";
    }
    fs << "}\n";

    return fs.str();
}
