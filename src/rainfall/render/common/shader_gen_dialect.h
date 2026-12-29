#pragma once

#include "dolphin/types.h"

#include <string>

namespace rainfall::shader {
enum class Lang {
    Hlsl,
    Msl,
};
} // namespace rainfall::shader

namespace rainfall::shader {

std::string preamble(Lang language, int maxDrawInstances);

} // namespace rainfall::shader
