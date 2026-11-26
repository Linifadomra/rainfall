#pragma once

#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/gx_internal/shader.h"
#include "dolphin/types.h"

#include <stddef.h>
#include <string>

#define RF_SHADER_GEN_MAX_DRAW_INSTANCES RF_GPU_MAX_DRAW_INSTANCES

#include "shader_gen_common.h"

struct RFShaderGenOptions {
    const char* glslVersionPrefix;
    bool explicitBindings;
    int maxDrawInstances;
    bool reversedDepth;
};

namespace rainfall::shadergen {
std::string vertexGLSL(const RFShaderConfig& config, const RFShaderGenOptions& options);
std::string fragmentGLSL(const RFShaderConfig& config, const RFShaderGenOptions& options, int* outNumSamplers);
} // namespace rainfall::shadergen


namespace rainfall::shadergen {
u64 fnv1aHashBytes(const void* data, size_t len);
} // namespace rainfall::shadergen

