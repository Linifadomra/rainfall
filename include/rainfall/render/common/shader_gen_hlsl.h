#pragma once

#include "rainfall/render/gx_internal/shader.h"

#include <string>

namespace rainfall::shadergen {
std::string vertexHLSL(const RFShaderConfig& config);
std::string fragmentHLSL(const RFShaderConfig& config, int* outNumSamplers);
} // namespace rainfall::shadergen

