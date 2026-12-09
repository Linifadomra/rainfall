#pragma once

#include "rainfall/render/gx_internal/shader.h"

#include <string>

namespace rainfall::shadergen {
std::string vertexHLSL(const rainfall::shader::Config& config);
std::string fragmentHLSL(const rainfall::shader::Config& config, int* outNumSamplers);
} // namespace rainfall::shadergen

