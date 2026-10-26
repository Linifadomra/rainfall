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

std::string rfShaderGenVertexShader(const RFShaderConfig& config,
                                    const RFShaderGenTarget& target);

std::string rfShaderGenFragmentShader(const RFShaderConfig& config,
                                      const RFShaderGenTarget& target,
                                      int* outNumSamplers);

void rfShaderGenInjectCustomFragment(std::string& fsSource, const std::string& customFS,
                                     RFShaderLang language);

struct RFShaderGenDepthToIA8Target {
    RFShaderLang language;
    bool explicitBindings;
    bool flipDepth;
};

std::string rfShaderGenDepthToIA8Vertex(const RFShaderGenDepthToIA8Target& target);
std::string rfShaderGenDepthToIA8Fragment(const RFShaderGenDepthToIA8Target& target);

struct RFShaderGenBootstrapTarget {
    RFShaderLang language;
    int maxDrawInstances;
    bool explicitBindings;  // GLSL only (deko3d)
    bool boneWithPrev;
    bool drawArray;
};

std::string rfShaderGenBootstrapVertex(const RFShaderGenBootstrapTarget& target);
std::string rfShaderGenBootstrapFragment(const RFShaderGenBootstrapTarget& target);
std::string rfShaderGenPostProcessVertex(bool flipV);

std::string rfShaderGenBloomBlurVertex(RFShaderLang language);
std::string rfShaderGenBloomBlurFragment(RFShaderLang language);

} // namespace rainfall::shader
