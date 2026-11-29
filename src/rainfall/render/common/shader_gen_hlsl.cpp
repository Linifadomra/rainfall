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
#define RF_HLSL_MAX_DRAW_INSTANCES 1
#else
#define RF_HLSL_MAX_DRAW_INSTANCES RF_GPU_MAX_DRAW_INSTANCES
#endif

namespace rainfall::shadergen {
static rainfall::shader::Target makeHLSLTarget() {
    rainfall::shader::Target target;
#ifdef __APPLE__
    target.language = rainfall::shader::Lang::Msl;
#else
    target.language = rainfall::shader::Lang::Hlsl;
#endif
    target.explicitBindings = false;
    target.reversedDepth = true;
    target.maxDrawInstances = RF_HLSL_MAX_DRAW_INSTANCES;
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

