#pragma once

#include "dolphin/types.h"

#include <string>

typedef enum RFShaderLang {
    RF_SHADER_LANG_GLSL,
    RF_SHADER_LANG_HLSL,
    RF_SHADER_LANG_MSL,
} RFShaderLang;

namespace rainfall::shader {

std::string rfShaderGenPreamble(RFShaderLang language, bool explicitBindings,
                                int maxDrawInstances, bool reversedDepth);

std::string rfShaderGenFramebufferFetchDefines(RFShaderLang language, bool enabled,
                                               int historySamplerSlot = -1);

std::string rfShaderGenDepthToIA8Preamble(RFShaderLang language, bool explicitBindings,
                                          bool flipDepth);

std::string rfShaderGenBootstrapPreamble(RFShaderLang language, bool fragment,
                                         int maxDrawInstances, bool explicitBindings,
                                         bool boneWithPrev, bool drawArray);

std::string rfShaderGenBloomBlurPreamble(RFShaderLang language, bool fragment);

} // namespace rainfall::shader
