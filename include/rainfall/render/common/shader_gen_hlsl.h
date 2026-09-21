#pragma once

#include "rainfall/render/gx_internal/shader.h"

#include <string>

std::string rfShaderGenVertexHLSL(const RFShaderConfig& config);
std::string rfShaderGenFragmentHLSL(const RFShaderConfig& config, int* outNumSamplers);
