#pragma once

#include "rainfall/render/gx_internal/shader.h"
#include "rainfall/render/gpu/gpu.h"
#include "shader_gen_dialect.h"

#include <sstream>
#include <string>

namespace rainfall::shadergen {
inline constexpr int kFsUboBinding = 3;
inline constexpr int kFsPaletteBinding = 1;
inline constexpr int kFsSamplerBindingBase = 2;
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
    int maxDrawInstances;    // becomes RF_MAX_DRAW_INSTANCES
    bool velocityMRT;        // HLSL only
};

std::string vertexShader(const Config& config,
                                    const Target& target);

std::string fragmentShader(const Config& config,
                                      const Target& target,
                                      int* outNumSamplers);

} // namespace rainfall::shader
