#pragma once

#include "dolphin/types.h"

#include <string>

typedef enum RFShaderLang {
    RF_SHADER_LANG_GLSL,
    RF_SHADER_LANG_HLSL,
} RFShaderLang;

namespace rainfall::shader {

std::string rfShaderGenPreamble(RFShaderLang language, bool explicitBindings,
                                int maxDrawInstances, bool reversedDepth);

} // namespace rainfall::shader
