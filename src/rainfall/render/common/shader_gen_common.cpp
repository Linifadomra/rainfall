#include "shader_gen_common.h"
#include "rainfall/render/gpu/shader_cache_envelope.h"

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

static thread_local char s_tevArgBuf[8][64];
static thread_local int  s_tevArgIdx = 0;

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

const char* tevColorArg(u8 arg, int stageIdx, const Config& config,
                        const TevStageConfig& stage) {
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

const char* tevAlphaArg(u8 arg, int stageIdx, const Config& config,
                        const TevStageConfig& stage) {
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

template <typename T>
static bool tevOutputInRange(const T& op, u8 zeroArg) {
    return op.clamp && op.d == zeroArg && op.bias == GX_TB_ZERO && op.op == GX_TEV_ADD &&
           (op.scale == GX_CS_SCALE_1 || op.scale == GX_CS_DIVIDE_2);
}

template <typename T>
static void writeTevRegular(std::ostringstream& fs, const T& stage, const char* d, const char* a,
                            const char* b, const char* c, u8 zeroArg, u8 oneArg) {
    const char* dBias =
        (stage.bias == GX_TB_ADDHALF) ? " + 128.0" : (stage.bias == GX_TB_SUBHALF) ? " - 128.0" : "";
    const char* scaleL =
        (stage.scale == GX_CS_SCALE_2) ? " * 2.0" : (stage.scale == GX_CS_SCALE_4) ? " * 4.0" : "";
    const bool aZero = stage.a == zeroArg;
    const bool bZero = stage.b == zeroArg;
    const bool cZero = stage.c == zeroArg;
    const bool cOne = oneArg != 0xFF && stage.c == oneArg;
    const bool aOne = oneArg != 0xFF && stage.a == oneArg;
    const bool bOne = oneArg != 0xFF && stage.b == oneArg;
    const bool dZero = stage.d == zeroArg && stage.bias == GX_TB_ZERO;
    const bool mixZero = (aZero && bZero) || (cZero && aZero) || (cOne && bZero);

    if (stage.scale == GX_CS_DIVIDE_2)
        fs << "floor((";
    if (mixZero) {
        fs << "((" << d << dBias << ")" << scaleL << ")";
    } else {
        if (!dZero || stage.op == GX_TEV_SUB)
            fs << "((" << d << dBias << ")" << scaleL << ") "
               << (stage.op == GX_TEV_SUB ? "-" : "+") << " ";
        if (cZero || stage.a == stage.b) {
            fs << "(" << a << scaleL << ")";
        } else if (cOne) {
            fs << "(" << b << scaleL << ")";
        } else if (aZero && bOne && stage.scale == GX_CS_SCALE_1) {
            fs << c;
        } else if (aOne && bZero && stage.scale == GX_CS_SCALE_1) {
            fs << "(255.0 - " << c << ")";
        } else {
            const char* roundBias = (stage.scale == GX_CS_DIVIDE_2) ? "" :
                                    (stage.op == GX_TEV_SUB)        ? " + (127.0 / 256.0)" :
                                                                      " + 0.5";
            fs << "floor(((" << a << " + (" << b << " - " << a << ") * ((" << c
               << " + step(128.0, " << c << ")) * (1.0 / 256.0)))" << scaleL << ")"
               << roundBias << ")";
        }
    }
    if (stage.scale == GX_CS_DIVIDE_2)
        fs << ") * 0.5)";
}

std::string vertexShader(const Config& config,
                                    const Target& target) {
    std::ostringstream vs;
    vs << preamble(target.language, target.explicitBindings,
                              target.maxDrawInstances, target.reversedDepth);

    bool hasLighting = false;
    for (int i = 0; i < 4; i++) {
        if (config.colorChans[i].lightingEnabled) { hasLighting = true; break; }
    }

    vs << "struct Light {\n";
    vs << "    float4 pos;\n";
    vs << "    float4 dir;\n";
    vs << "    float4 color;\n";
    vs << "    float4 cosAtt;\n";
    vs << "    float4 distAtt;\n";
    vs << "};\n\n";

    vs << "struct DrawXform {\n";
    vs << "    RF_MAT4 modelView;\n";
#if RF_GPU_MOTION_VECTORS
    vs << "    RF_MAT4 prevModelView;\n";
#endif
    vs << "    float4 normalMtx[3];\n";
    vs << "};\n\n";

    vs << "RF_UNIFORM(DrawUniforms, b0, space1, 0)\n";
    vs << "    DrawXform u_draw[RF_MAX_DRAW_INSTANCES];\n";
    vs << "RF_UNIFORM_END\n\n";

    if (config.useBones) {
        vs << "RF_UNIFORM(BoneUniforms, b2, space1, 2)\n";
        vs << "    RF_MAT4 u_boneMtx[" << gpu::kMaxBoneMatrices << "];\n";
#if RF_GPU_MOTION_VECTORS
        vs << "    RF_MAT4 u_prevBoneMtx[" << gpu::kMaxBoneMatrices << "];\n";
        vs << "    RF_MAT4 u_prevProjection;\n";
#endif
        vs << "    uint u_hasBones;\n";
        vs << "    uint _bonePad0, _bonePad1, _bonePad2;\n";
        vs << "    float4 u_boneNrmMtx[" << (gpu::kMaxBoneMatrices * 3) << "];\n";
        vs << "RF_UNIFORM_END\n\n";
    } else {
        vs << "RF_DUMMY_BONE_UNIFORMS\n\n";
    }

    vs << "RF_UNIFORM(StateUniforms, b1, space1, 1)\n";
    vs << "    RF_MAT4 u_projection;\n";
    vs << "    RF_MAT4 u_texMtx[10];\n";
    vs << "    RF_MAT4 u_ptTexMtx[10];\n";
    vs << "    Light u_lights[8];\n";
    vs << "    float4 u_matColor[2];\n";
    vs << "    float4 u_ambColor[2];\n";
    vs << "    uint4 u_lightMask;\n";
    // in OGL, VS and FS are compiled together resulting in a duplicate for u_timeVec
    if (target.language == Lang::Glsl) {
        vs << "    float4 u_vsTimeVec;\n";
        vs << "RF_UNIFORM_END\n";
        vs << "#define u_timeVec u_vsTimeVec\n\n";
    } else {
        vs << "    float4 u_timeVec;\n";
        vs << "RF_UNIFORM_END\n\n";
    }

    vs << "RF_VS_INPUT_BEGIN\n";
    vs << "RF_ATTR(0, float3, position)\n";
    vs << "RF_ATTR(1, float3, normal)\n";
    vs << "RF_ATTR(2, float4, color0)\n";
    vs << "RF_ATTR(3, float4, color1)\n";
    for (int i = 0; i < 2; i++)
        vs << "RF_ATTR(" << (4 + i) << ", float2, tex" << i << ")\n";
    vs << "RF_ATTR(6, uint, boneIdx)\n";
    vs << "RF_ATTR(7, float2, tex2)\n";
    vs << "RF_INSTANCE_DECL\n";
    vs << "RF_VS_INPUT_END\n\n";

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

    vs << "RF_VS_OUTPUT_BEGIN\n";
    vs << "RF_OUT_POSITION_DECL\n";
    vs << "RF_OUT_DECL(float4, color0, COLOR0)\n";
    vs << "RF_OUT_DECL(float4, color1, COLOR1)\n";
    for (int i = 0; i < numTexCoords; i++) {
        vs << "RF_OUT_DECL(float4, texCoord" << i << ", TEXCOORD" << i << ")\n";
    }
    if (target.velocityMRT)
        vs << "RF_OUT_DECL(float2, motionVec, TEXCOORD15)\n";
    vs << "RF_VS_OUTPUT_END\n\n";

    vs << "RF_VS_MAIN_BEGIN\n";
    vs << "    float3 position = RF_IN(position);\n";
    vs << "    float3 normal   = RF_IN(normal);\n";
    vs << "    float4 color0   = RF_IN(color0);\n";
    vs << "    float4 color1   = RF_IN(color1);\n";
    vs << "    // INJECT_BEFORE_TRANSFORM\n";
    vs << "    RF_MAT4 mv = u_draw[RF_INSTANCE_ID].modelView;\n";
#if RF_GPU_MOTION_VECTORS
    if (target.velocityMRT)
        vs << "    RF_MAT4 prevModelView = u_draw[RF_INSTANCE_ID].prevModelView;\n";
#endif
    vs << "    float4 nrmRow0 = u_draw[RF_INSTANCE_ID].normalMtx[0];\n";
    vs << "    float4 nrmRow1 = u_draw[RF_INSTANCE_ID].normalMtx[1];\n";
    vs << "    float4 nrmRow2 = u_draw[RF_INSTANCE_ID].normalMtx[2];\n";

    if (config.preTransformedPos) {
        vs << "    float4 viewPos = float4(position, 1.0);\n";
        if (target.reversedDepth) {
            vs << "    RF_OUT_POSITION = float4(position.xy, 1.0 - position.z, 1.0);\n\n";
        } else {
            vs << "    RF_OUT_POSITION = float4(position, 1.0);\n\n";
        }
    } else {
        vs << "    float4 viewPos;\n";
#if RF_GPU_MOTION_VECTORS
        if (target.velocityMRT)
            vs << "    float4 prevViewPos;\n";
#endif
        if (config.useBones) {
            vs << "    if (u_hasBones != 0u) {\n";
            vs << "        viewPos = mul(u_boneMtx[RF_IN(boneIdx) & 0xFFu], float4(position, 1.0));\n";
#if RF_GPU_MOTION_VECTORS
            if (target.velocityMRT)
                vs << "        prevViewPos = mul(u_prevBoneMtx[RF_IN(boneIdx) & 0xFFu], float4(position, 1.0));\n";
#endif
            vs << "    } else {\n";
            vs << "        viewPos = mul(mv, float4(position, 1.0));\n";
#if RF_GPU_MOTION_VECTORS
            if (target.velocityMRT)
                vs << "        prevViewPos = mul(prevModelView, float4(position, 1.0));\n";
#endif
            vs << "    }\n";
        } else {
            vs << "    viewPos = mul(mv, float4(position, 1.0));\n";
#if RF_GPU_MOTION_VECTORS
            if (target.velocityMRT)
                vs << "    prevViewPos = mul(prevModelView, float4(position, 1.0));\n";
#endif
        }
        vs << "    RF_OUT_POSITION = mul(u_projection, viewPos);\n\n";
    }

    if (hasLighting || hasNormalTexGen(&config)) {
        vs << "    float3 mvNrm;\n";
        if (config.useBones) {
            vs << "    if (u_hasBones != 0u) {\n";
            vs << "        uint nrmBase = (RF_IN(boneIdx) & 0xFFu) * 3u;\n";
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

            std::string colVtx = "color" + std::to_string(ch);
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
                        vs << "            float specAngle = (dot(mvNrm, ldir) >= 0.0) ? max(0.0, dot(mvNrm, lt.dir.xyz)) : 0.0;\n";
                        vs << "            float cosAttn = dot(lt.cosAtt.xyz, float3(1.0, specAngle, specAngle * specAngle));\n";
                        vs << "            float distAttn = dot(lt.distAtt.xyz, float3(1.0, specAngle, specAngle * specAngle));\n";
                        attnExpr = "max(0.0, cosAttn / max(distAttn, 0.0001))";
                    } else if (needSpot) {
                        vs << "            float cosine = max(0.0, dot(ldir, lt.dir.xyz));\n";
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
                        vs << "            " << lightVar << " += round((" << factorExpr << ") * (" << colExpr
                           << " * 255.0));\n";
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

            vs << "        RF_OUT(color" << ch << ") = float4(litRGB, litA);\n";
            vs << "    }\n";
        }
    } else {
        for (int ch = 0; ch < 2; ch++) {
            const auto& ccColor = config.colorChans[ch * 2];
            const auto& ccAlpha = config.colorChans[ch * 2 + 1];
            std::string colVtx = "color" + std::to_string(ch);
            std::string matIdx = std::to_string(ch);
            std::string colorSrc = (ccColor.matSrc == GX_SRC_VTX) ? (colVtx + ".rgb") : ("u_matColor[" + matIdx + "].rgb");
            std::string alphaSrc = (ccAlpha.matSrc == GX_SRC_VTX) ? (colVtx + ".a") : ("u_matColor[" + matIdx + "].a");
            vs << "    RF_OUT(color" << ch << ") = float4(" << colorSrc << ", " << alphaSrc << ");\n";
        }
    }
    vs << "\n";

    for (int i = 0; i < numTexCoords; i++) {
        vs << "    RF_OUT(texCoord" << i << ") = float4(0.0, 0.0, 0.0, 0.0);\n";
    }
    auto texCoordOut = [&](int i) {
        bool is3x4 = (i < config.numTexGens && config.texGens[i].type == GX_TG_MTX3x4);
        return "RF_OUT(texCoord" + std::to_string(i) + ")" + (is3x4 ? ".xyz" : ".xy");
    };

    int numTexGensClamped = config.numTexGens > 8 ? 8 : config.numTexGens;
    for (int i = 0; i < numTexGensClamped; i++) {
        const auto& tcg = config.texGens[i];

        if (tcg.type == GX_TG_SRTG) {
            std::string colorSrc = (tcg.src == GX_TG_COLOR1) ? "RF_OUT(color1)" : "RF_OUT(color0)";
            vs << "    " << texCoordOut(i) << " = " << colorSrc << ".rg;\n";
            continue;
        }

        std::string src;
        switch (tcg.src) {
            case GX_TG_POS:  src = "float4(position, 1.0)"; break;
            case GX_TG_NRM:  src = "float4(mvNrm, 1.0)"; break;
            case GX_TG_TEX0: src = "float4(RF_IN(tex0), 0.0, 1.0)"; break;
            case GX_TG_TEX1: src = "float4(RF_IN(tex1), 0.0, 1.0)"; break;
            case GX_TG_TEX2: src = "float4(RF_IN(tex2), 0.0, 1.0)"; break;
            case GX_TG_TEX3: src = "float4(RF_IN(tex1), 0.0, 1.0)"; break;
            case GX_TG_TEX4: src = "float4(RF_IN(tex1), 0.0, 1.0)"; break;
            case GX_TG_TEX5: src = "float4(RF_IN(tex1), 0.0, 1.0)"; break;
            case GX_TG_TEX6: src = "float4(RF_IN(tex1), 0.0, 1.0)"; break;
            case GX_TG_TEX7: src = "float4(RF_IN(tex1), 0.0, 1.0)"; break;
            case GX_TG_COLOR0: src = "float4(RF_OUT(color0).r, RF_OUT(color0).g, 0.0, 1.0)"; break;
            case GX_TG_COLOR1: src = "float4(RF_OUT(color1).r, RF_OUT(color1).g, 0.0, 1.0)"; break;
            default:         src = "float4(RF_IN(tex0), 0.0, 1.0)"; break;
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
            else if (tcg.src == GX_TG_NRM)    coordExpr = need3 ? "mvNrm.xyz" : "mvNrm.xy";
            else if (tcg.src == GX_TG_COLOR0) coordExpr = need3 ? "RF_OUT(color0).rgb" : "RF_OUT(color0).rg";
            else if (tcg.src == GX_TG_COLOR1) coordExpr = need3 ? "RF_OUT(color1).rgb" : "RF_OUT(color1).rg";
            else {
                int texIdx = tcg.src >= GX_TG_TEX0 ? tcg.src - GX_TG_TEX0 : 0;
                if (texIdx > 2) texIdx = 2;
                std::string texN = "RF_IN(tex" + std::to_string(texIdx) + ")";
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
                pre = "mul(mv, " + src + ")";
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
                coordExpr = "RF_IN(tex" + std::to_string(i > 1 ? 1 : i) + ")";
                coordDim = 2;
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
                identity = need3 ? "RF_OUT(color0).rgb" : "RF_OUT(color0).rg";
            } else if (tcg.src == GX_TG_COLOR1) {
                identity = need3 ? "RF_OUT(color1).rgb" : "RF_OUT(color1).rg";
            } else {
                int texIdx = tcg.src >= GX_TG_TEX0 ? tcg.src - GX_TG_TEX0 : 0;
                if (texIdx > 2) texIdx = 2;
                std::string texN = "RF_IN(tex" + std::to_string(texIdx) + ")";
                identity = need3 ? "float3(" + texN + ", 1.0)" : texN;
            }
            std::string idxSrc = (tcg.src == GX_TG_NRM) ? "float4(normal, 1.0)" : src;
            std::string sel = "((RF_IN(boneIdx) >> " + std::to_string(gpu::kTexmtxShift + 4 * i) + "u) & 0xFu)";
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
                vs << "        " << texCoordOut(i) << " = mul(u_ptTexMtx[" << postIdx
                   << "], float4(preCoord, 1.0))" << swiz << ";\n";
            } else {
                vs << "        " << texCoordOut(i) << " = preCoord" << swiz << ";\n";
            }
            vs << "    }\n";
        } else {
            vs << "    " << texCoordOut(i) << " = " << coordExpr << ";\n";
        }
    }

    for (int i = numTexGensClamped; i < numTexCoords; i++) {
        vs << "    " << texCoordOut(i) << " = RF_IN(tex" << (i > 1 ? 1 : i) << ");\n";
    }
    if (config.numTexGens == 0 && numTexCoords <= 1) {
        vs << "    RF_OUT(texCoord0).xy = RF_IN(tex0);\n";
    }

    if (target.velocityMRT) {
        if (config.preTransformedPos) {
            vs << "    RF_OUT(motionVec) = float2(0.0, 0.0);\n";
        } else {
            vs << "    {\n";
            vs << "        float4 prevClip = mul(u_prevProjection, prevViewPos);\n";
            vs << "        float2 currNdc = RF_OUT_POSITION.xy / max(RF_OUT_POSITION.w, 1e-5);\n";
            vs << "        float2 prevNdc = prevClip.xy / max(prevClip.w, 1e-5);\n";
            vs << "        float2 currUv = float2(currNdc.x * 0.5 + 0.5, 0.5 - currNdc.y * 0.5);\n";
            vs << "        float2 prevUv = float2(prevNdc.x * 0.5 + 0.5, 0.5 - prevNdc.y * 0.5);\n";
            vs << "        RF_OUT(motionVec) = (prevUv - currUv) * float2(u_resolutionX, u_resolutionY);\n";
            vs << "    }\n";
        }
    }

    vs << "RF_VS_MAIN_END\n";

    return target.language == Lang::Glsl ? expandGlslNames(vs.str()) : vs.str();
}

static bool targetSupportsSceneDepth(const Target& target) {
    if (target.language == Lang::Glsl)
        return !target.explicitBindings;
    return true;
}

static bool stageSamplesBgCopy(const Config& config, const TevStageConfig& stage,
                               int numSamplers) {
    if (stage.indTexMtxId == GX_ITM_OFF || stage.texMapId >= 8 || (int)stage.texMapId >= numSamplers)
        return false;
    if (stage.indTexWrapS != GX_ITW_OFF || stage.indTexWrapT != GX_ITW_OFF)
        return false;
    const u8 bit = (u8)(1u << stage.texMapId);
    return (config.efbIndirectDepthMask & bit) && !(config.texIndexedSampling & bit);
}

static void writeSceneDepthSamplers(std::ostringstream& fs, Lang language, int slot) {
    if (language == Lang::Msl) {
        fs << "texture2d<float> rfSceneDepth [[texture(" << slot << ")]];\n";
        fs << "sampler rfSceneDepthSamp [[sampler(" << slot << ")]];\n";
        fs << "texture2d<float> rfBgCopy [[texture(" << (slot + 1) << ")]];\n";
        fs << "sampler rfBgCopySamp [[sampler(" << (slot + 1) << ")]];\n";
    } else if (language == Lang::Glsl) {
        fs << "uniform sampler2D rfSceneDepth;\n";
        fs << "uniform sampler2D rfBgCopy;\n";
    } else {
#if HAS_STRATUS_RENDERER
        fs << "[[vk::binding(" << slot << ", 0)]] ";
#endif
        fs << "Texture2D<float> rfSceneDepth : register(t" << slot << ", space2);\n";
#if HAS_STRATUS_RENDERER
        fs << "[[vk::binding(" << slot << ", 1)]] ";
#endif
        fs << "SamplerState rfSceneDepthSamp : register(s" << slot << ", space2);\n";
#if HAS_STRATUS_RENDERER
        fs << "[[vk::binding(" << (slot + 1) << ", 0)]] ";
#endif
        fs << "Texture2D rfBgCopy : register(t" << (slot + 1) << ", space2);\n";
#if HAS_STRATUS_RENDERER
        fs << "[[vk::binding(" << (slot + 1) << ", 1)]] ";
#endif
        fs << "SamplerState rfBgCopySamp : register(s" << (slot + 1) << ", space2);\n";
    }
}

static void writeSceneDepthMacros(std::ostringstream& fs, const Target& target) {
    if (target.language == Lang::Msl) {
        fs << "#define RF_SCENE_DEPTH_PARAM texture2d<float> rfSceneDepth,\n";
        fs << "#define RF_SCENE_DEPTH_ARG rfSceneDepth,\n";
        fs << "#define RF_SCENE_DEPTH_MAIN_ARG samplers.rfSceneDepth,\n";
    } else {
        fs << "#define RF_SCENE_DEPTH_PARAM\n";
        fs << "#define RF_SCENE_DEPTH_ARG\n";
        fs << "#define RF_SCENE_DEPTH_MAIN_ARG\n";
    }
    if (target.language == Lang::Glsl && target.reversedDepth)
        fs << "#define RF_SCENE_DEPTH_FRAG_POS float4(gl_FragCoord.xy, gl_FragCoord.z, 1.0)\n";
    else if (target.language == Lang::Glsl)
        fs << "#define RF_SCENE_DEPTH_FRAG_POS float4(gl_FragCoord.xy, 1.0 - gl_FragCoord.z, 1.0)\n";
    else
        fs << "#define RF_SCENE_DEPTH_FRAG_POS RF_FS_IN(position)\n";
}

static void writeSceneDepthLoad(std::ostringstream& fs, const Target& target) {
    if (target.language == Lang::Msl) {
        fs << "    int2 size = int2(rfSceneDepth.get_width(), rfSceneDepth.get_height());\n";
        fs << "    return rfSceneDepth.read(uint2(clamp(int2(px), int2(0, 0), size - 1))).r;\n";
    } else if (target.language == Lang::Glsl) {
        fs << "    int2 size = textureSize(rfSceneDepth, 0);\n";
        fs << "    float depth = texelFetch(rfSceneDepth, clamp(int2(px), int2(0, 0), size - 1), 0).r;\n";
        fs << (target.reversedDepth ? "    return depth;\n" : "    return 1.0 - depth;\n");
    } else {
        fs << "    uint w, h;\n";
        fs << "    rfSceneDepth.GetDimensions(w, h);\n";
        fs << "    return rfSceneDepth.Load(int3(clamp(int2(px), int2(0, 0), int2(w, h) - 1), 0));\n";
    }
}

static void writeSceneDepthHelpers(std::ostringstream& fs, const Target& target) {
    writeSceneDepthMacros(fs, target);
    fs << "float rfSceneDepthAt(RF_SCENE_DEPTH_PARAM float2 px) {\n";
    writeSceneDepthLoad(fs, target);
    fs << "}\n";
    fs << "bool rfSceneDepthBlocked(RF_SCENE_DEPTH_PARAM float2 center, float2 stepX, float2 stepY, float limit) {\n";
    fs << "    float nearest = rfSceneDepthAt(RF_SCENE_DEPTH_ARG center);\n";
    fs << "    nearest = max(nearest, rfSceneDepthAt(RF_SCENE_DEPTH_ARG center + stepX + stepY));\n";
    fs << "    nearest = max(nearest, rfSceneDepthAt(RF_SCENE_DEPTH_ARG center + stepX - stepY));\n";
    fs << "    nearest = max(nearest, rfSceneDepthAt(RF_SCENE_DEPTH_ARG center - stepX + stepY));\n";
    fs << "    nearest = max(nearest, rfSceneDepthAt(RF_SCENE_DEPTH_ARG center - stepX - stepY));\n";
    fs << "    return nearest > limit;\n";
    fs << "}\n";
    fs << "float rfIndBgMode(RF_SCENE_DEPTH_PARAM float2 baseUV, float2 offsetUV, float2 texDims, float4 fragPos) {\n";
    fs << "    float2 du = ddx(baseUV);\n";
    fs << "    float2 dv = ddy(baseUV);\n";
    fs << "    float det = du.x * dv.y - du.y * dv.x;\n";
    fs << "    if (abs(det) < 1e-12) return 0.0;\n";
    fs << "    float invDet = 1.0 / det;\n";
    fs << "    float2 texel = 1.0 / max(texDims, float2(1.0, 1.0));\n";
    fs << "    float2 stepX = float2(dv.y, -du.y) * texel.x * invDet;\n";
    fs << "    float2 stepY = float2(-dv.x, du.x) * texel.y * invDet;\n";
    fs << "    float2 delta = offsetUV - baseUV;\n";
    fs << "    float2 center = fragPos.xy + float2(delta.x * dv.y - delta.y * dv.x, du.x * delta.y - du.y * delta.x) * invDet;\n";
    fs << "    return rfSceneDepthBlocked(RF_SCENE_DEPTH_ARG center, stepX, stepY, fragPos.z * 1.01) ? 1.0 : 0.0;\n";
    fs << "}\n\n";
}

std::string fragmentShader(const Config& config,
                                      const Target& target,
                                      int* outNumSamplers) {
    std::ostringstream fs;
    fs << preamble(target.language, target.explicitBindings,
                              target.maxDrawInstances, target.reversedDepth);

    const int fsUboBinding = target.explicitBindings ? shadergen::kDeko3dFsUboBinding : 3;
    fs << "RF_UNIFORM(FSUniforms, b0, space3, " << fsUboBinding << ")\n";
    fs << "    float4 u_tevReg[4];\n";
    fs << "    float4 u_kColor[4];\n";
    fs << "    float4 u_fsMatColor[2];\n";
    fs << "    float4 u_fsAmbColor[2];\n";
    fs << "    float4 u_fogColor;\n";
    fs << "    float4 u_fogParams;\n";
    fs << "    float4 u_indTexMtx[3];\n";
    fs << "    float4 u_indTexMtxScale[3];\n";
    fs << "    float4 u_texCoordManual;\n";
    fs << "    float4 u_texSize[8];\n";
    fs << "    float4 u_timeVec;\n";
    fs << "    float4 u_texCoordScale[8];\n";
    fs << "    float4 u_fogRangeK[3];\n";
    fs << "RF_UNIFORM_END\n\n";

    if (config.texIndexedSampling != 0) {
        fs << "RF_UNIFORM(FSPaletteUniforms, b1, space3, " << shadergen::kDeko3dFsPaletteBinding << ")\n";
        fs << "    float4 u_palette[256];\n";
        fs << "RF_UNIFORM_END\n\n";
    } else {
        fs << "RF_DUMMY_PALETTE_UNIFORMS\n\n";
    }

    int numSamplers = countTexSamplers(&config);
    const bool sceneDepthAware = config.efbIndirectDepthMask != 0 && targetSupportsSceneDepth(target);
    if (outNumSamplers) *outNumSamplers = numSamplers + (sceneDepthAware ? 2 : 0);
    fs << "RF_SAMPLERS_BEGIN\n";
    for (int i = 0; i < numSamplers; i++) {
        int binding = shadergen::kDeko3dFsSamplerBindingBase + i;
        fs << "RF_TEXTURE2D(tex" << i << ", " << binding << ", t" << i << ")\n";
        fs << "RF_SAMPLER(samp" << i << ", " << binding << ", s" << i << ")\n";
    }
    if (sceneDepthAware)
        writeSceneDepthSamplers(fs, target.language, numSamplers);
    fs << "RF_SAMPLERS_END\n\n";

    fs << "RF_FS_INPUT_BEGIN\n";
    fs << "RF_FS_POSITION_DECL\n";
    fs << "RF_FS_IN_DECL(float4, color0, COLOR0)\n";
    fs << "RF_FS_IN_DECL(float4, color1, COLOR1)\n";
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
        fs << "RF_FS_IN_DECL(float4, texCoord" << i << ", TEXCOORD" << i << ")\n";
    }
    if (target.velocityMRT)
        fs << "RF_FS_IN_DECL(float2, motionVec, TEXCOORD15)\n";
    fs << "RF_FS_INPUT_END\n\n";

    bool needsOverflow = false;
    for (int stageIdx = 0; stageIdx < config.numTevStages; stageIdx++) {
        const auto& s = config.tevStages[stageIdx];
        if (!colorArgIsUnitRange(s.color.a) || !colorArgIsUnitRange(s.color.b) || !colorArgIsUnitRange(s.color.c) ||
            !alphaArgIsUnitRange(s.alpha.a) || !alphaArgIsUnitRange(s.alpha.b) || !alphaArgIsUnitRange(s.alpha.c)) {
            needsOverflow = true;
            break;
        }
    }
    if (config.numTevStages > 0) {
        const auto& lastStage = config.tevStages[config.numTevStages - 1];
        if (!lastStage.color.clamp || !lastStage.alpha.clamp) {
            needsOverflow = true;
        }
    }
    if (needsOverflow) {
        fs << "float tev_overflow(float v) { return float(int(round(v * 255.0)) & 255) / 255.0; }\n";
        fs << "float3 tev_overflow3(float3 v) { return float3(tev_overflow(v.r), tev_overflow(v.g), tev_overflow(v.b)); }\n\n";
    }

    if ((config.texIndexedSampling & config.texIndexedLinear & config.texIndexedMemory) != 0) {
        fs << "RF_PALETTE_BILINEAR0_SIG {\n";
        fs << "    float2 ts = rfTexSize(t);\n";
        fs << "    float2 st = uv * ts - 0.5;\n";
        fs << "    float2 ip = floor(st);\n";
        fs << "    float2 fw = frac(st);\n";
        fs << "    float2 invTs = 1.0 / ts;\n";
        fs << "    float i00 = RF_PALETTE_BILINEAR_TEXLOD((ip + float2(0.5, 0.5)) * invTs, 0.0).r;\n";
        fs << "    float i10 = RF_PALETTE_BILINEAR_TEXLOD((ip + float2(1.5, 0.5)) * invTs, 0.0).r;\n";
        fs << "    float i01 = RF_PALETTE_BILINEAR_TEXLOD((ip + float2(0.5, 1.5)) * invTs, 0.0).r;\n";
        fs << "    float i11 = RF_PALETTE_BILINEAR_TEXLOD((ip + float2(1.5, 1.5)) * invTs, 0.0).r;\n";
        fs << "    float4 c00 = u_palette[clamp(int(i00 * 255.0 + 0.5), 0, 255)];\n";
        fs << "    float4 c10 = u_palette[clamp(int(i10 * 255.0 + 0.5), 0, 255)];\n";
        fs << "    float4 c01 = u_palette[clamp(int(i01 * 255.0 + 0.5), 0, 255)];\n";
        fs << "    float4 c11 = u_palette[clamp(int(i11 * 255.0 + 0.5), 0, 255)];\n";
        fs << "    return lerp(lerp(c00, c10, fw.x), lerp(c01, c11, fw.x), fw.y);\n";
        fs << "}\n\n";
    }
    if ((config.texIndexedSampling & config.texIndexedLinear & ~config.texIndexedMemory) != 0) {
        fs << "RF_PALETTE_BILINEAR_SIG {\n";
        fs << "    float2 ts0 = rfTexSize(t);\n";
        fs << "    float2 ddxV = ddx(uv * ts0);\n";
        fs << "    float2 ddyV = ddy(uv * ts0);\n";
        fs << "    float dsq = max(dot(ddxV, ddxV), dot(ddyV, ddyV));\n";
        fs << "    float lod = 0.5 * log2(max(dsq, 1.0e-8));\n";
        fs << "    int mip = int(max(floor(lod + 0.5), 0.0));\n";
        fs << "    float2 ts = rfTexSizeMip(t, mip);\n";
        fs << "    if (ts.x < 1.0 || ts.y < 1.0) { mip = 0; ts = rfTexSizeMip(t, 0); }\n";
        fs << "    float2 st = uv * ts - 0.5;\n";
        fs << "    float2 ip = floor(st);\n";
        fs << "    float2 fw = frac(st);\n";
        fs << "    float2 invTs = 1.0 / ts;\n";
        fs << "    float mipF = float(mip);\n";
        fs << "    float i00 = RF_PALETTE_BILINEAR_TEXLOD((ip + float2(0.5, 0.5)) * invTs, mipF).r;\n";
        fs << "    float i10 = RF_PALETTE_BILINEAR_TEXLOD((ip + float2(1.5, 0.5)) * invTs, mipF).r;\n";
        fs << "    float i01 = RF_PALETTE_BILINEAR_TEXLOD((ip + float2(0.5, 1.5)) * invTs, mipF).r;\n";
        fs << "    float i11 = RF_PALETTE_BILINEAR_TEXLOD((ip + float2(1.5, 1.5)) * invTs, mipF).r;\n";
        fs << "    float4 c00 = u_palette[clamp(int(i00 * 255.0 + 0.5), 0, 255)];\n";
        fs << "    float4 c10 = u_palette[clamp(int(i10 * 255.0 + 0.5), 0, 255)];\n";
        fs << "    float4 c01 = u_palette[clamp(int(i01 * 255.0 + 0.5), 0, 255)];\n";
        fs << "    float4 c11 = u_palette[clamp(int(i11 * 255.0 + 0.5), 0, 255)];\n";
        fs << "    return lerp(lerp(c00, c10, fw.x), lerp(c01, c11, fw.x), fw.y);\n";
        fs << "}\n\n";
    }
    if (config.zTexOp != GX_ZT_DISABLE) {
        fs << "float rfDecodeZTex(float4 zTexel, uint fmt) {\n";
        fs << "    if (fmt == " << (int)GX_TF_Z8 << "u) {\n";
        fs << "        return floor(zTexel.a * 255.0 + 0.5) / 16777215.0;\n";
        fs << "    }\n";
        fs << "    if (fmt == " << (int)GX_TF_Z24X8 << "u) {\n";
        fs << "        float z24 = floor(zTexel.r * 255.0 + 0.5) * 65536.0 + floor(zTexel.g * 255.0 + 0.5) * 256.0 + floor(zTexel.b * 255.0 + 0.5);\n";
        fs << "        return z24 / 16777215.0;\n";
        fs << "    }\n";
        fs << "    float z16 = floor(zTexel.a * 255.0 + 0.5) * 256.0 + floor(zTexel.r * 255.0 + 0.5);\n";
        fs << "    return z16 / 16777215.0;\n";
        fs << "}\n";
        fs << "RF_Z_DEPTH_DECL\n";
        fs << "RF_APPLY_ZTEX_SIG {\n";
        fs << "    if (zOp == " << (int)GX_ZT_DISABLE << "u) return texSample;\n";
        fs << "    float texZ = rfDecodeZTex(texSample, zFmt) + zBias / 16777215.0;\n";
        fs << "    if (zOp == " << (int)GX_ZT_REPLACE << "u) rfZTexDepth = saturate(texZ);\n";
        fs << "    else if (zOp == " << (int)GX_ZT_ADD << "u) rfZTexDepth = saturate(fragZ + texZ);\n";
        fs << "    return texSample;\n";
        fs << "}\n\n";
    }

    if (sceneDepthAware)
        writeSceneDepthHelpers(fs, target);

    const bool zTexDepth = (config.zTexOp != GX_ZT_DISABLE);
    if (target.velocityMRT || zTexDepth) {
        fs << "RF_FS_OUTPUT_STRUCT_BEGIN\n";
        fs << "RF_OUTPUT_ATTR_COLOR\n";
        if (target.velocityMRT) fs << "RF_OUTPUT_ATTR_VELOCITY\n";
        if (zTexDepth) fs << "RF_OUTPUT_ATTR_DEPTH\n";
        fs << "RF_FS_OUTPUT_STRUCT_END\n";
    }
    fs << "RF_FS_OUT_DECL\n";
    if (target.velocityMRT || zTexDepth) fs << "RF_FS_MAIN_BEGIN_MRT\n";
    else fs << "RF_FS_MAIN_BEGIN_PLAIN\n";

    fs << "    float fragZ = RF_FRAG_Z;\n";
    if (zTexDepth) {
        fs << "    RF_Z_DEPTH_LOCAL_INIT(fragZ)\n";
    }
    for (int i = 0; i < numTexCoords; i++) {
        bool is3x4 = (i < config.numTexGens && config.texGens[i].type == GX_TG_MTX3x4);
        if (is3x4) {
            fs << "    float2 texUV" << i << " = RF_FS_IN(texCoord" << i << ").xy / RF_FS_IN(texCoord" << i << ").zz;\n";
        } else {
            fs << "    float2 texUV" << i << " = RF_FS_IN(texCoord" << i << ").xy;\n";
        }
    }
    fs << "    float4 prev = u_tevReg[0];\n";
    fs << "    float4 tevReg0 = u_tevReg[1];\n";
    fs << "    float4 tevReg1 = u_tevReg[2];\n";
    fs << "    float4 tevReg2 = u_tevReg[3];\n";
    fs << "    float4 rasColor = RF_FS_IN(color0);\n";
    if (config.numIndStages > 0) {
        fs << "    float2 indPrevOffset = float2(0.0, 0.0);\n";
    }
    fs << "    // INJECT_BEFORE_TEV\n\n";

    const char* regName[] = {"prev", "tevReg0", "tevReg1", "tevReg2"};
    bool hasRawColor[4] = {}, hasRawAlpha[4] = {};
    bool clampedColor[4] = {}, clampedAlpha[4] = {};
    fs << "    float4 raw0, raw1, raw2, raw3;\n";
    const auto wrap256 = [](const std::string& expr) {
        return "(" + expr + " - 256.0 * floor((" + expr + ") * (1.0 / 256.0)))";
    };
    const auto tevRawColor = [&](u8 arg, const char* var, bool wrap) {
        const unsigned reg = arg / 2;
        const bool alpha = (arg & 1) != 0;
        const bool fromReg = arg <= GX_CC_A2;
        const std::string raw =
            (fromReg && (alpha ? hasRawAlpha[reg] : hasRawColor[reg]))
                ? tevArgFmt("raw%u.%s", reg, alpha ? "aaa" : "rgb")
                : ("floor(" + std::string(var) + " * 255.0 + 0.5)");
        const bool unit =
            colorArgIsUnitRange(arg) || (fromReg && (alpha ? clampedAlpha[reg] : clampedColor[reg]));
        return (!wrap || unit) ? raw : wrap256(raw);
    };
    const auto tevRawAlpha = [&](u8 arg, const char* var, bool wrap) {
        const bool fromReg = arg <= GX_CA_A2;
        const std::string raw =
            (fromReg && hasRawAlpha[arg])
                ? tevArgFmt("raw%u.a", static_cast<unsigned>(arg))
                : ("floor(" + std::string(var) + " * 255.0 + 0.5)");
        const bool unit = alphaArgIsUnitRange(arg) || (fromReg && clampedAlpha[arg]);
        return (!wrap || unit) ? raw : wrap256(raw);
    };

    unsigned alphaReg = GX_TEVPREV;
    for (int stageIdx = 0; stageIdx < config.numTevStages; stageIdx++) {
        const auto& stage = config.tevStages[stageIdx];

        fs << "    {\n";

        if (stage.channelId == GX_COLOR0A0 || stage.channelId == GX_COLOR0)
            fs << "        rasColor = RF_FS_IN(color0);\n";
        else if (stage.channelId == GX_COLOR1A1 || stage.channelId == GX_COLOR1)
            fs << "        rasColor = RF_FS_IN(color1);\n";

        bool hasIndirect = (config.numIndStages > 0) &&
                           ((stage.indTexMtxId != GX_ITM_OFF) || stage.indTexAddPrev);
        bool indOffsetGenerated = false;
        const bool stageUsesBg =
            sceneDepthAware && hasIndirect && stageSamplesBgCopy(config, stage, numSamplers);
        bool stageBgTestEmitted = false;
        if (hasIndirect) {
            bool regTexValid = (stage.texMapId != 0xFF && stage.texMapId < 8 &&
                                (int)stage.texMapId < numSamplers);
            fs << "        float2 indDims = float2(1.0, 1.0);\n";
            if (regTexValid) {
                fs << "        indDims = u_texSize[" << (int)stage.texMapId << "].xy;\n";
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
                        fs << "        float2 indMapDims = u_texSize[" << indTexMap << "].xy;\n";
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

                        if ((config.texIntensity >> indTexMap) & 1) {
                            fs << "        float4 indRaw = RF_SAMPLE(tex" << indTexMap << ", samp" << indTexMap
                               << ", indMapUV);\n";
                            fs << "        float3 indTexVal = 255.0 * indRaw.abg;\n";
                            fs << "        if (((int(u_timeVec.w + 0.5) >> " << indTexMap << ") & 1) != 0) indTexVal = 255.0 * indRaw.rrr;\n";
                            fs << "        else if (((int(u_timeVec.w + 0.5) >> " << (indTexMap + 8) << ") & 1) != 0) indTexVal = 255.0 * indRaw.grr;\n";
                        } else {
                            fs << "        float3 indTexVal = 255.0 * RF_SAMPLE(tex" << indTexMap << ", samp" << indTexMap
                               << ", indMapUV).abg;\n";
                        }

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

                        auto emitWrap = [&](const char* comp, u8 wrap) {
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
                        emitWrap("x", stage.indTexWrapS);
                        emitWrap("y", stage.indTexWrapT);
                        fs << "        float2 indTexelCoord = indBase + indMtxOffset;\n";
                        if (stage.indTexAddPrev) {
                            fs << "        indTexelCoord += indPrevOffset;\n";
                        }
                        fs << "        indPrevOffset = indTexelCoord;\n";
                        fs << "        float2 indOffset = indTexelCoord / max(indDims, float2(1.0, 1.0));\n";
                        if (stageUsesBg) {
                            stageBgTestEmitted = true;
                            fs << "        float2 indBgBaseUV = indScaledTC / max(indDims, float2(1.0, 1.0));\n";
                            fs << "        float indBgMode = rfIndBgMode(RF_SCENE_DEPTH_MAIN_ARG indBgBaseUV, "
                                  "indOffset, indDims, RF_SCENE_DEPTH_FRAG_POS);\n";
                        }
                    }
                }
            }
        }

        if (stage.texMapId != 0xFF && stage.texMapId < 8 && (int)stage.texMapId < numSamplers) {
            int tcId = (stage.texCoordId < numTexCoords) ? stage.texCoordId : 0;
            bool indexedSamp = ((config.texIndexedSampling >> stage.texMapId) & 1) != 0;
            bool indexedLin = ((config.texIndexedLinear >> stage.texMapId) & 1) != 0;
            std::string uvName = "texUV" + std::to_string(tcId);
            if ((config.texCoordManualMask >> tcId) & 1) {
                uvName = "scUV" + std::to_string(stageIdx);
                fs << "        float2 " << uvName << " = texUV" << tcId << " * (u_texCoordScale[" << tcId
                   << "].yz / max(u_texSize[" << (int)stage.texMapId << "].xy, float2(1.0, 1.0)));\n";
            }
            if (!indOffsetGenerated) {
                const std::string quantUV = "qUV" + std::to_string(stageIdx);
                fs << "        float2 " << quantUV << ";\n";
                fs << "        { float2 quantScale = max(u_texSize[" << (int)stage.texMapId
                   << "].xy, float2(1.0, 1.0)) * 128.0; " << quantUV << " = trunc(" << uvName
                   << " * quantScale) / quantScale; }\n";
                uvName = quantUV;
            }
            const std::string coordArg = indOffsetGenerated ? std::string("indOffset") : uvName;
            const std::string biasArg = "u_texSize[" + std::to_string((int)stage.texMapId) + "].z";
            if (config.texDebugMode == 1) {
                fs << "        float4 texSample" << stageIdx << " = float4(1.0, 1.0, 1.0, 1.0);\n";
            } else if (config.texDebugMode == 2) {
                fs << "        float checkSel" << stageIdx << " = step(0.5, frac((floor(" << coordArg
                   << ".x * 8.0) + floor(" << coordArg << ".y * 8.0)) * 0.5));\n";
                fs << "        float4 texSample" << stageIdx << " = float4(checkSel" << stageIdx
                   << " + (1.0 - checkSel" << stageIdx << ") * 0.125, (1.0 - checkSel" << stageIdx
                   << ") * 0.125, checkSel" << stageIdx << " + (1.0 - checkSel" << stageIdx
                   << ") * 0.125, 1.0);\n";
            } else if (config.texDebugMode == 3) {
                fs << "        float4 texSample" << stageIdx << " = float4(frac(" << coordArg << ".x), frac("
                   << coordArg << ".y), 0.0, 1.0);\n";
            } else if (indexedSamp && indexedLin && ((config.texIndexedMemory >> stage.texMapId) & 1)) {
                fs << "        float4 texSample" << stageIdx << " = RF_PALETTE_BILINEAR0_CALL(tex"
                   << (int)stage.texMapId << ", samp" << (int)stage.texMapId << ", " << coordArg << ");\n";
            } else if (indexedSamp && indexedLin) {
                fs << "        float4 texSample" << stageIdx << " = RF_PALETTE_BILINEAR_CALL(tex"
                   << (int)stage.texMapId << ", samp" << (int)stage.texMapId << ", " << coordArg << ");\n";
            } else if (indexedSamp) {
                fs << "        float idxR" << stageIdx << " = RF_SAMPLE_BIAS(tex" << (int)stage.texMapId
                   << ", samp" << (int)stage.texMapId << ", " << coordArg << ", " << biasArg << ").r;\n";
                fs << "        int palIdx" << stageIdx << " = clamp(int(idxR" << stageIdx
                   << " * 255.0 + 0.5), 0, 255);\n";
                fs << "        float4 texSample" << stageIdx << " = u_palette[palIdx" << stageIdx << "];\n";
            } else {
                fs << "        float4 texSample" << stageIdx << " = RF_SAMPLE_BIAS(tex" << (int)stage.texMapId
                   << ", samp" << (int)stage.texMapId << ", " << coordArg << ", " << biasArg << ");\n";
                if (stageBgTestEmitted && indOffsetGenerated)
                    fs << "        if (indBgMode > 0.5) texSample" << stageIdx
                       << " = RF_SAMPLE_LOD(rfBgCopy, rfBgCopySamp, " << coordArg << ", 0.0);\n";
            }
            if (!indexedSamp && ((config.texIntensity >> stage.texMapId) & 1)) {
                fs << "        if (((int(u_timeVec.w + 0.5) >> " << (int)stage.texMapId << ") & 1) != 0) texSample"
                   << stageIdx << " = texSample" << stageIdx << ".rrrr;\n";
                fs << "        else if (((int(u_timeVec.w + 0.5) >> " << (int)stage.texMapId + 8 << ") & 1) != 0) texSample"
                   << stageIdx << " = texSample" << stageIdx << ".rrrg;\n";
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
                fs << "        " << t << " = float4(" << y << ", " << y << ", " << y << ", "
                   << (keepAlpha ? t + ".a" : y) << ");\n";
            }
            if (config.zTexOp != GX_ZT_DISABLE) {
                fs << "        texSample" << stageIdx << " = RF_APPLY_ZTEX(texSample" << stageIdx
                   << ", fragZ, " << (int)config.zTexOp << "u, " << (int)config.zTexFmt << "u, "
                   << config.zTexBias << ".0);\n";
            }
        } else {
            fs << "        float4 texSample" << stageIdx << " = RF_WHITE4;\n";
        }

        const std::string cA = tevColorArg(stage.color.a, stageIdx, config, stage);
        const std::string cB = tevColorArg(stage.color.b, stageIdx, config, stage);
        const std::string cC = tevColorArg(stage.color.c, stageIdx, config, stage);
        const std::string cD = tevColorArg(stage.color.d, stageIdx, config, stage);

        fs << "        float3 cA = " << cA << ";\n";
        fs << "        float3 cB = " << cB << ";\n";
        fs << "        float3 cC = " << cC << ";\n";
        fs << "        float3 cD = " << cD << ";\n";

        const unsigned colorReg = stage.color.outReg < 4 ? stage.color.outReg : 0;
        const bool isColorComp = (stage.color.op >= GX_TEV_COMP_R8_GT);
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
                fs << "        " << regName[colorReg] << ".rgb = clamp(colorResult, 0.0, 1.0);\n";
            else
                fs << "        " << regName[colorReg] << ".rgb = clamp(colorResult, -1024.0 / 255.0, 1023.0 / 255.0);\n";
        } else {
            fs << "        float3 iA = " << tevRawColor(stage.color.a, "cA", true) << ";\n";
            fs << "        float3 iB = " << tevRawColor(stage.color.b, "cB", true) << ";\n";
            fs << "        float3 iC = " << tevRawColor(stage.color.c, "cC", true) << ";\n";
            fs << "        float3 iD = " << tevRawColor(stage.color.d, "cD", false) << ";\n";
            fs << "        float3 colorResult = ";
            writeTevRegular(fs, stage.color, "iD", "iA", "iB", "iC", GX_CC_ZERO, GX_CC_ONE);
            fs << ";\n";
            if (tevOutputInRange(stage.color, GX_CC_ZERO))
                fs << "        raw" << colorReg << ".rgb = colorResult;\n";
            else
                fs << "        raw" << colorReg << ".rgb = clamp(colorResult, "
                   << (stage.color.clamp ? "0.0, 255.0" : "-1024.0, 1023.0") << ");\n";
            fs << "        " << regName[colorReg] << ".rgb = raw"
               << colorReg << ".rgb * (1.0 / 255.0);\n";
        }
        hasRawColor[colorReg] = !isColorComp;
        clampedColor[colorReg] = stage.color.clamp != 0;

        const std::string aA = tevAlphaArg(stage.alpha.a, stageIdx, config, stage);
        const std::string aB = tevAlphaArg(stage.alpha.b, stageIdx, config, stage);
        const std::string aC = tevAlphaArg(stage.alpha.c, stageIdx, config, stage);
        const std::string aD = tevAlphaArg(stage.alpha.d, stageIdx, config, stage);

        fs << "        float aA = " << aA << ";\n";
        fs << "        float aB = " << aB << ";\n";
        fs << "        float aC = " << aC << ";\n";
        fs << "        float aD = " << aD << ";\n";

        alphaReg = stage.alpha.outReg < 4 ? stage.alpha.outReg : 0;
        const bool isAlphaComp = (stage.alpha.op >= GX_TEV_COMP_R8_GT);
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
                fs << "        " << regName[alphaReg] << ".a = clamp(alphaResult, 0.0, 1.0);\n";
            else
                fs << "        " << regName[alphaReg] << ".a = clamp(alphaResult, -1024.0 / 255.0, 1023.0 / 255.0);\n";
        } else {
            fs << "        float iAa = " << tevRawAlpha(stage.alpha.a, "aA", true) << ";\n";
            fs << "        float iAb = " << tevRawAlpha(stage.alpha.b, "aB", true) << ";\n";
            fs << "        float iAc = " << tevRawAlpha(stage.alpha.c, "aC", true) << ";\n";
            fs << "        float iAd = " << tevRawAlpha(stage.alpha.d, "aD", false) << ";\n";
            fs << "        float alphaResult = ";
            writeTevRegular(fs, stage.alpha, "iAd", "iAa", "iAb", "iAc", GX_CA_ZERO, 0xFF);
            fs << ";\n";
            if (tevOutputInRange(stage.alpha, GX_CA_ZERO))
                fs << "        raw" << alphaReg << ".a = alphaResult;\n";
            else
                fs << "        raw" << alphaReg << ".a = clamp(alphaResult, "
                   << (stage.alpha.clamp ? "0.0, 255.0" : "-1024.0, 1023.0") << ");\n";
            fs << "        " << regName[alphaReg] << ".a = raw"
               << alphaReg << ".a * (1.0 / 255.0);\n";
        }
        hasRawAlpha[alphaReg] = !isAlphaComp;
        clampedAlpha[alphaReg] = stage.alpha.clamp != 0;

        fs << "    }\n\n";
    }

    if (config.numTevStages > 0) {
        const TevStageConfig& lastStage = config.tevStages[config.numTevStages - 1];
        if (lastStage.color.outReg != GX_TEVPREV && lastStage.color.outReg < 4)
            fs << "    prev.rgb = " << regName[lastStage.color.outReg] << ".rgb;\n";
        if (lastStage.alpha.outReg != GX_TEVPREV && lastStage.alpha.outReg < 4)
            fs << "    prev.a = " << regName[lastStage.alpha.outReg] << ".a;\n";
        if (!lastStage.color.clamp)
            fs << "    prev.rgb = tev_overflow3(prev.rgb);\n";
        if (!lastStage.alpha.clamp)
            fs << "    prev.a = tev_overflow(prev.a);\n";
    }

    if (config.alphaCompareEnabled) {
        if (hasRawAlpha[alphaReg])
            fs << "    int alphaRef = int(raw" << alphaReg << ".a) & 255;\n";
        else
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
        if (config.fogRangeAdj) {
            fs << "    {\n";
            fs << "        float offset = (2.0 * (RF_FS_SCREEN_X * _timePad.x)) - 1.0 - u_fogParams.w;\n";
            fs << "        float floatindex = clamp(9.0 - abs(offset) * 9.0, 0.0, 9.0);\n";
            fs << "        uint idx = uint(floatindex);\n";
            fs << "        float2 k01 = (idx & 1u) != 0u ? float2(u_fogRangeK[0].y, u_fogRangeK[0].z) : float2(u_fogRangeK[0].x, u_fogRangeK[0].y);\n";
            fs << "        float2 k23 = (idx & 1u) != 0u ? float2(u_fogRangeK[0].w, u_fogRangeK[1].x) : float2(u_fogRangeK[0].z, u_fogRangeK[0].w);\n";
            fs << "        float2 k45 = (idx & 1u) != 0u ? float2(u_fogRangeK[1].y, u_fogRangeK[1].z) : float2(u_fogRangeK[1].x, u_fogRangeK[1].y);\n";
            fs << "        float2 k67 = (idx & 1u) != 0u ? float2(u_fogRangeK[1].w, u_fogRangeK[2].x) : float2(u_fogRangeK[1].z, u_fogRangeK[1].w);\n";
            fs << "        float2 k89 = (idx & 1u) != 0u ? u_fogRangeK[2].yy : u_fogRangeK[2].xy;\n";
            fs << "        float2 k03 = (idx & 2u) != 0u ? k23 : k01;\n";
            fs << "        float2 k47 = (idx & 2u) != 0u ? k67 : k45;\n";
            fs << "        float2 kp = (idx & 8u) != 0u ? k89 : ((idx & 4u) != 0u ? k47 : k03);\n";
            fs << "        float k = lerp(kp.x, kp.y, frac(floatindex));\n";
            fs << "        fogZe *= sqrt(offset * offset + k * k) / k;\n";
            fs << "    }\n";
        }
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
        fs << "    prev.a = " << (int)config.dstAlphaValue << ".0 / 255.0;\n";
    }

    if (config.pixelFmt == GX_PF_RGB565_Z16 || config.pixelFmt == GX_PF_RGBA6_Z24) {
        fs << "    {\n";
        if (config.pixelFmt == GX_PF_RGB565_Z16) {
            fs << "        int3 c = int3(floor(saturate(prev.rgb) * 255.0 + 0.5));\n";
            fs << "        int r = c.r >> 3, g = c.g >> 2, b = c.b >> 3;\n";
            fs << "        prev.rgb = float3((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2))"
                  " * (1.0 / 255.0);\n";
            fs << "        prev.a = 1.0;\n";
        } else {
            fs << "        int4 c = int4(floor(saturate(prev) * 255.0 + 0.5)) >> 2;\n";
            fs << "        prev = float4((c << 2) | (c >> 4)) * (1.0 / 255.0);\n";
        }
        fs << "    }\n";
    }

    if (config.outDebugMode == 1) {
        const char* depthExpr = target.language != Lang::Glsl ? "RF_FS_IN(position).z"
                                : target.reversedDepth        ? "gl_FragCoord.z"
                                                              : "(1.0 - gl_FragCoord.z)";
        fs << "    { float dbgDepth = " << depthExpr << "; prev = float4(dbgDepth, dbgDepth, dbgDepth, 1.0); }\n";
    } else if (config.outDebugMode == 2) {
        fs << "    prev = float4(0.1, 0.1, 0.1, 1.0);\n";
    }

    fs << "    // INJECT_BEFORE_RETURN\n";
    if (target.velocityMRT || zTexDepth) {
        fs << "    RF_FS_OUTPUT_OBJ_DECL\n";
        fs << "    RF_FS_WRITE_COLOR_MRT(prev)\n";
        if (target.velocityMRT)
            fs << "    RF_FS_WRITE_VELOCITY_MRT(float4(RF_FS_IN(motionVec), 0.0, 0.0))\n";
        if (zTexDepth)
            fs << "    RF_FS_WRITE_DEPTH_MRT(RF_FS_DEPTH_EXPR(rfZTexDepth))\n";
        fs << "    RF_FS_MAIN_END_MRT\n";
    } else {
        fs << "    RF_FS_WRITE_COLOR_PLAIN(prev)\n";
        fs << "    RF_FS_MAIN_END_PLAIN\n";
    }

    return target.language == Lang::Glsl ? expandGlslNames(fs.str()) : fs.str();
}

void injectCustomFragment(std::string& fsSource, const std::string& customFS,
                                     Lang language) {
    if (customFS.empty()) return;

    const std::string targetTag = rainfall::shadercache::getTargetHookTag(customFS, "INJECT_BEFORE_RETURN");
    const std::string tagToFind = "// " + targetTag;

    std::string injection;
    const char* anchor;
    if (language == Lang::Glsl) {
        injection = "\n"
                    "#define float3 vec3\n#define float4 vec4\n#define float2 vec2\n#define float1 float\n"
                    "#define saturate(x) clamp(x, 0.0, 1.0)\n"
                    "    {\n"
                    "        struct PSInput { vec4 position; };\n"
                    "        PSInput input;\n"
                    "        input.position = gl_FragCoord;\n"
                    "        " + customFS + "\n"
                    "    }\n";
        anchor = "fragColor = prev;";
    } else {
        injection = "\n    {\n        " + customFS + "\n    }\n";
        anchor = "return prev;";
    }

    size_t pos = fsSource.find(tagToFind);
    if (pos != std::string::npos) {
        fsSource.insert(pos + tagToFind.length(), injection);
        return;
    }

    size_t fallbackPos = fsSource.rfind(anchor);
    if (fallbackPos != std::string::npos) {
        fsSource.insert(fallbackPos, injection);
    }
}

std::string depthToIA8Vertex(const DepthToIA8Target& target) {
    std::ostringstream vs;
    vs << depthToIA8Preamble(target.language, target.explicitBindings, target.flipDepth);
    vs << "RF_IA8_VS_PREAMBLE\n";
    vs << "RF_IA8_VS_SIGNATURE\n";
    vs << "    float2 uv = float2((RF_IA8_VERTEX_ID << 1) & 2, RF_IA8_VERTEX_ID & 2);\n";
    vs << "    RF_IA8_VS_POSITION = float4(uv * 2.0 - 1.0, 0.0, 1.0);\n";
    vs << "    RF_IA8_VS_TEXCOORD\n";
    vs << "RF_IA8_VS_END\n";
    return vs.str();
}

std::string depthToIA8Fragment(const DepthToIA8Target& target) {
    std::ostringstream fs;
    fs << depthToIA8Preamble(target.language, target.explicitBindings, target.flipDepth);
    fs << "RF_IA8_FS_SIGNATURE\n";
    fs << "    RF_IA8_SRC_UV\n";
    fs << "    float depth = RF_IA8_DEPTH;\n";
    fs << "    float z16 = depth * 65535.0;\n";
    fs << "    float intensity = floor(z16 / 256.0) / 255.0;\n";
    fs << "    float alpha = fmod(z16, 256.0) / 255.0;\n";
    fs << "    RF_IA8_WRITE(float4(intensity, intensity, intensity, alpha))\n";
    fs << "RF_IA8_END\n";
    return fs.str();
}

std::string bootstrapVertex(const BootstrapTarget& target) {
    std::ostringstream vs;
    vs << bootstrapPreamble(target.language, false, target.maxDrawInstances,
                                       target.explicitBindings, target.boneWithPrev, target.drawArray);
    vs << "RF_BOOT_VS_MAIN\n";
    vs << "    float4 worldPos;\n";
    vs << "    if (u_hasBones != 0u) {\n";
    vs << "        worldPos = RF_BOOT_MUL(u_boneMtx[RF_BOOT_INPUT(boneIdx) & 0xFFu], float4(RF_BOOT_INPUT(position), 1.0));\n";
    vs << "    } else {\n";
    vs << "        worldPos = RF_BOOT_MUL(RF_BOOT_MODELVIEW, float4(RF_BOOT_INPUT(position), 1.0));\n";
    vs << "    }\n";
    vs << "    RF_BOOT_VS_POSITION = RF_BOOT_MUL(u_projection, worldPos);\n";
    vs << "    RF_BOOT_VS_COLOR_OUT = RF_BOOT_INPUT(color0);\n";
    vs << "RF_BOOT_VS_END\n";
    return target.language == Lang::Glsl ? expandGlslNames(vs.str()) : vs.str();
}

std::string bootstrapFragment(const BootstrapTarget& target) {
    std::ostringstream fs;
    fs << bootstrapPreamble(target.language, true, target.maxDrawInstances,
                                       target.explicitBindings, target.boneWithPrev, target.drawArray);
    fs << "RF_BOOT_FS_MAIN\n";
    fs << "    RF_BOOT_FS_WRITE(RF_BOOT_FS_COLOR)\n";
    fs << "RF_BOOT_FS_END\n";
    return fs.str();
}

std::string bloomBlurVertex(Lang language) {
    std::ostringstream vs;
    vs << bloomBlurPreamble(language, false);
    vs << "RF_BLUR_VS_MAIN\n";
    return vs.str();
}

std::string bloomBlurFragment(Lang language) {
    std::ostringstream fs;
    fs << bloomBlurPreamble(language, true);
    fs << "RF_BLUR_FS_MAIN\n"
          "    uint w, h;\n"
          "    RF_BLUR_TEX_DIMS(w, h);\n"
          "    int2 c = RF_BLUR_POS;\n"
          "    int2 axis = RF_BLUR_AXIS;\n"
          "    float4 sum = float4(0.0, 0.0, 0.0, 0.0);\n"
          "    float count = 0.0;\n"
          "    int radius = RF_BLUR_RADIUS;\n"
          "    for (int o = -radius; o <= radius; o++) {\n"
          "        int2 p = c + axis * o;\n"
          "        if (p.x >= 0 && p.y >= 0 && p.x < int(w) && p.y < int(h)) {\n"
          "            sum += RF_BLUR_LOAD(p);\n"
          "            count += 1.0;\n"
          "        }\n"
          "    }\n"
          "    RF_BLUR_FS_WRITE(sum / max(count, 1.0));\n"
          "RF_BLUR_FS_END\n";
    return fs.str();
}

} // namespace rainfall::shader
