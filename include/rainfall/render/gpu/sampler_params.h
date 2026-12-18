#pragma once

#ifndef RAINFALL_GPU_SAMPLER_PARAMS_H
#define RAINFALL_GPU_SAMPLER_PARAMS_H

#include "dolphin/gx/GXEnum.h"
#include "dolphin/types.h"
#include "rainfall/render/common/efb_copy_policy.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/texture/texture_pack.h"

#include <cmath>

namespace rainfall::gpu {

struct SamplerParams {
    u8 wrapS;
    u8 wrapT;
    u8 minFilter;
    u8 magFilter;
    u8 maxAniso;
    f32 minLOD;
    f32 maxLOD;
    f32 lodBias;
};

static inline f32 resolutionLodBias(int renderWidth, int gameWidth) {
    if (gameWidth > 0 && renderWidth > gameWidth)
        return log2f((float)renderWidth / (float)gameWidth);
    return 0.0f;
}

static inline f32 drawLodBiasFor(const DrawCommand& cmd, f32 resolutionBias) {
    const bool isGlowBlend = cmd.renderState.blendMode == GX_BM_BLEND &&
                             cmd.renderState.srcFactor == GX_BL_SRCALPHA &&
                             cmd.renderState.dstFactor == GX_BL_ONE && cmd.renderState.depthWrite == 0;
    return isGlowBlend ? resolutionBias : 0.0f;
}

static inline SamplerParams computeSamplerParams(const TexBinding& binding, f32 drawLodBias,
                                                 int applySmallEfbLod, int gameWidth,
                                                 bool clampToEdge, const void* resolvedTexture) {
    SamplerParams p = {};
    rainfall::efb::applyTexSamplerPolicy(applySmallEfbLod, binding.width, gameWidth,
                                         binding.lodBias + drawLodBias, binding.minFilter,
                                         binding.magFilter, &p.lodBias, &p.minFilter, &p.magFilter);
    p.wrapS = clampToEdge ? 0 : binding.wrapS;
    p.wrapT = clampToEdge ? 0 : binding.wrapT;
    p.maxAniso = binding.maxAniso;
    p.minLOD = binding.minLOD;
    p.maxLOD = (binding.maxLODFloat > 0.0f) ? binding.maxLODFloat : (f32)binding.maxLOD;
    rainfall::texpack::adjustSampler(resolvedTexture, &p.minFilter, &p.minLOD, &p.maxLOD);
    return p;
}

} // namespace rainfall::gpu

#endif
