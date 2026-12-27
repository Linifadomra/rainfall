#pragma once

#include "dolphin/types.h"

#include <string>

namespace rainfall::shader {
enum class Lang {
    Glsl,
    Hlsl,
    Msl,
};
} // namespace rainfall::shader

namespace rainfall::shader {

std::string preamble(Lang language, bool explicitBindings,
                                int maxDrawInstances, bool reversedDepth);

std::string depthToIA8Preamble(Lang language, bool explicitBindings,
                                          bool flipDepth);

std::string bootstrapPreamble(Lang language, bool fragment,
                                         int maxDrawInstances, bool explicitBindings,
                                         bool boneWithPrev, bool drawArray);

std::string bloomBlurPreamble(Lang language, bool fragment, bool depthAware = false);

std::string expandGlslNames(std::string source);

} // namespace rainfall::shader
