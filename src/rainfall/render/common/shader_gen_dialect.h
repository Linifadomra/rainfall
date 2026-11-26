#pragma once

#include "dolphin/types.h"

#include <string>

typedef enum RFShaderLang {
    RF_SHADER_LANG_GLSL,
    RF_SHADER_LANG_HLSL,
    RF_SHADER_LANG_MSL,
} RFShaderLang;

namespace rainfall::shader {

std::string preamble(RFShaderLang language, bool explicitBindings,
                                int maxDrawInstances, bool reversedDepth);

std::string depthToIA8Preamble(RFShaderLang language, bool explicitBindings,
                                          bool flipDepth);

std::string bootstrapPreamble(RFShaderLang language, bool fragment,
                                         int maxDrawInstances, bool explicitBindings,
                                         bool boneWithPrev, bool drawArray);

std::string bloomBlurPreamble(RFShaderLang language, bool fragment);

} // namespace rainfall::shader
