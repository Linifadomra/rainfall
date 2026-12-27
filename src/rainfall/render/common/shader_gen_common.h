#pragma once

#include "rainfall/render/gx_internal/shader.h"
#include "rainfall/render/gpu/gpu.h"
#include "shader_gen_dialect.h"

#include <sstream>
#include <string>

namespace rainfall::shadergen {
inline constexpr int kDeko3dFsUboBinding = 0;
inline constexpr int kDeko3dFsPaletteBinding = 1;
inline constexpr int kDeko3dFsSamplerBindingBase = 2;
} // namespace rainfall::shadergen

namespace rainfall::shader {

const char* swapCh(u8 chan);

bool colorArgIsUnitRange(u8 arg);
bool alphaArgIsUnitRange(u8 arg);
const char* konstColor(u8 kcSel);
const char* konstAlpha(u8 kaSel);
const char* tevColorArg(u8 arg, int stageIdx, const Config& config,
                        const TevStageConfig& stage);
const char* tevAlphaArg(u8 arg, int stageIdx, const Config& config,
                        const TevStageConfig& stage);
const char* tevBias(u8 bias);
const char* tevScale(u8 scale);

std::string stTo3x4Src(std::string src, u8 tgSrc);

const char* tevArgFmt(const char* fmt, ...);

struct Target {
    Lang language;
    bool explicitBindings;   // GLSL only
    bool reversedDepth;      // GLSL only
    int maxDrawInstances;    // becomes RF_MAX_DRAW_INSTANCES
    bool velocityMRT;        // HLSL only
};

std::string vertexShader(const Config& config,
                                    const Target& target);

std::string fragmentShader(const Config& config,
                                      const Target& target,
                                      int* outNumSamplers);

void injectCustomFragment(std::string& fsSource, const std::string& customFS,
                                     Lang language);

struct DepthToIA8Target {
    Lang language;
    bool explicitBindings;
    bool flipDepth;
};

std::string depthToIA8Vertex(const DepthToIA8Target& target);
std::string depthToIA8Fragment(const DepthToIA8Target& target);

struct BootstrapTarget {
    Lang language;
    int maxDrawInstances;
    bool explicitBindings;  // GLSL only (deko3d)
    bool boneWithPrev;
    bool drawArray;
};

std::string bootstrapVertex(const BootstrapTarget& target);
std::string bootstrapFragment(const BootstrapTarget& target);
std::string postProcessVertex(bool flipV);

std::string bloomBlurVertex(Lang language);
std::string bloomBlurFragment(Lang language, bool depthAware = false);

} // namespace rainfall::shader
