#include "rainfall/render/common/shader_gen_hlsl.h"

#include "dolphin/gx.h"
#include "rainfall/render/gpu/gpu.h"
#include "shader_gen_common.h"
#include "shader_gen_dialect.h"

#include <cstdio>
#include <cstdarg>
#include <sstream>
#include <string>

#if PLATFORM_ANDROID || PLATFORM_IOS
namespace rainfall::shadergen {
inline constexpr int kHlslMaxDrawInstances = 1;
} // namespace rainfall::shadergen
#else
namespace rainfall::shadergen {
inline constexpr int kHlslMaxDrawInstances = rainfall::gpu::kMaxDrawInstances;
} // namespace rainfall::shadergen
#endif

namespace rainfall::shadergen {
static rainfall::shader::Target makeHLSLTarget() {
    rainfall::shader::Target target;
#if defined(__APPLE__) && !HAS_STRATUS_RENDERER
    target.language = rainfall::shader::Lang::Msl;
#else
    target.language = rainfall::shader::Lang::Hlsl;
#endif
    target.explicitBindings = false;
    target.reversedDepth = true;
    target.maxDrawInstances = rainfall::shadergen::kHlslMaxDrawInstances;
    target.velocityMRT = rainfall::gpu::motionVelocityMRTEnabled() != 0;
    return target;
}

std::string vertexHLSL(const rainfall::shader::Config& config) {
    return rainfall::shader::vertexShader(config, rainfall::shadergen::makeHLSLTarget());
}

std::string fragmentHLSL(const rainfall::shader::Config& config, int* outNumSamplers) {
    return rainfall::shader::fragmentShader(config, rainfall::shadergen::makeHLSLTarget(), outNumSamplers);
}
} // namespace rainfall::shadergen

