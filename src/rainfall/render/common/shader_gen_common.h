#pragma once

#include "rainfall/render/gx_internal/shader.h"
#include "rainfall/render/gpu/gpu.h"
#include "shader_gen_dialect.h"

#include <sstream>
#include <string>

#define RF_SHADER_GEN_DEKO3D_FS_UBO_BINDING 0
#define RF_SHADER_GEN_DEKO3D_FS_PALETTE_BINDING 1
#define RF_SHADER_GEN_DEKO3D_FS_SAMPLER_BINDING_BASE 2

namespace rainfall::shader {

const char* swapCh(u8 chan);

bool colorArgIsUnitRange(u8 arg);
bool alphaArgIsUnitRange(u8 arg);
const char* konstColor(u8 kcSel);
const char* konstAlpha(u8 kaSel);
const char* tevColorArg(u8 arg, int stageIdx, const RFShaderConfig& config,
                        const RFShaderTevStageConfig& stage);
const char* tevAlphaArg(u8 arg, int stageIdx, const RFShaderConfig& config,
                        const RFShaderTevStageConfig& stage);
const char* tevBias(u8 bias);
const char* tevScale(u8 scale);

std::string stTo3x4Src(std::string src, u8 tgSrc);

const char* tevArgFmt(const char* fmt, ...);

struct RFShaderGenTarget {
    RFShaderLang language;
    bool explicitBindings;   // GLSL only
    bool reversedDepth;      // GLSL only
    int maxDrawInstances;    // becomes RF_MAX_DRAW_INSTANCES
    bool velocityMRT;        // HLSL only
};

std::string vertexShader(const RFShaderConfig& config,
                                    const RFShaderGenTarget& target);

std::string fragmentShader(const RFShaderConfig& config,
                                      const RFShaderGenTarget& target,
                                      int* outNumSamplers);

void injectCustomFragment(std::string& fsSource, const std::string& customFS,
                                     RFShaderLang language);

struct RFShaderGenDepthToIA8Target {
    RFShaderLang language;
    bool explicitBindings;
    bool flipDepth;
};

std::string depthToIA8Vertex(const RFShaderGenDepthToIA8Target& target);
std::string depthToIA8Fragment(const RFShaderGenDepthToIA8Target& target);

struct RFShaderGenBootstrapTarget {
    RFShaderLang language;
    int maxDrawInstances;
    bool explicitBindings;  // GLSL only (deko3d)
    bool boneWithPrev;
    bool drawArray;
};

std::string bootstrapVertex(const RFShaderGenBootstrapTarget& target);
std::string bootstrapFragment(const RFShaderGenBootstrapTarget& target);
std::string postProcessVertex(bool flipV);

std::string bloomBlurVertex(RFShaderLang language);
std::string bloomBlurFragment(RFShaderLang language);

} // namespace rainfall::shader
