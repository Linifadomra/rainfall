#pragma once

#include "dolphin/types.h"

#include <math.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    RF_SAMPLER_BIAS_FLOAT_BITS = 0,
    RF_SAMPLER_BIAS_QUANT_1_16 = 1,
} RFSamplerBiasKeyMode;

}

namespace rainfall::gpu {
static inline u64 samplerCachePackKey(u8 wrapS, u8 wrapT, u8 minFilter, u8 magFilter, f32 minLOD,
                                        f32 maxLOD, f32* inoutLodBias, u8 maxAniso,
                                        RFSamplerBiasKeyMode biasMode) {
    u32 biasKey = 0;
    if (inoutLodBias) {
        if (biasMode == RF_SAMPLER_BIAS_QUANT_1_16) {
            s32 biasQuant = (s32)lroundf(*inoutLodBias * 16.0f);
            *inoutLodBias = (f32)biasQuant / 16.0f;
            biasKey = (u32)biasQuant;
        } else {
            memcpy(&biasKey, inoutLodBias, sizeof(biasKey));
        }
    }

    float clampedMin = (minLOD < 0.0f) ? 0.0f : (minLOD > 15.0f) ? 15.0f : minLOD;
    float clampedMax = (maxLOD < 0.0f) ? 0.0f : (maxLOD > 15.0f) ? 15.0f : maxLOD;
    u8 minLodKey = (u8)(clampedMin * 16.0f + 0.5f);
    u8 maxLodKey = (u8)(clampedMax * 16.0f + 0.5f);

    return ((u64)biasKey << 32) | ((u64)minLodKey << 24) | ((u64)maxLodKey << 16) |
           ((u64)(wrapS & 3) << 12) | ((u64)(wrapT & 3) << 10) | ((u64)(minFilter & 7) << 6) |
           ((u64)(magFilter & 3) << 4) | ((u64)(maxAniso & 3));
}
} // namespace rainfall::gpu
