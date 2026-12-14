#pragma once

#include "dolphin/types.h"

namespace rainfall::render::fog {

inline void computeCoefs(u8 type, f32 startZ, f32 endZ, f32 nearZ, f32 farZ, f32 out[3]) {
    const f32 depthRange = farZ - nearZ;
    const f32 fogRange = endZ - startZ;
    if (depthRange != 0.0f && fogRange != 0.0f && (type & 8)) {
        out[0] = depthRange / fogRange;
        out[1] = 0.0f;
        out[2] = (startZ - nearZ) / fogRange;
    } else if (depthRange != 0.0f && fogRange != 0.0f) {
        out[0] = (farZ * nearZ) / (depthRange * fogRange);
        out[1] = farZ / depthRange;
        out[2] = startZ / fogRange;
    } else {
        out[0] = 0.0f;
        out[1] = 0.5f;
        out[2] = 0.0f;
    }
}

} // namespace rainfall::render::fog
