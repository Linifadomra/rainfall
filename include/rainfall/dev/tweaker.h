#pragma once

#ifndef RF_DEV_TWEAKER_H
#define RF_DEV_TWEAKER_H

#include "dolphin/types.h"
#include "rainfall/render/gx_internal/state.h"
#include "rainfall/render/gpu/gpu.h"

#if RAINFALL_DEV_MODE

namespace rainfall::dev {
struct GXOverrides {
    bool forceWireframe;
    bool forceNoTextures;
    bool forceNoBlend;
    bool forceNoDepthWrite;
    bool forceNoDepthTest;
    bool forceNoCull;
    bool forceNoFog;
    bool forceNoLighting;

    bool replaceTexturesCheckerboard;
    bool replaceTexturesUVGradient;

    s32 isolateTevStage;

    bool showAlphaAsGrayscale;

    f32 alphaOverride;

    s32 overrideBlendSrc;
    s32 overrideBlendDst;
    s32 overrideDepthFunc;
    s32 overrideCullMode;

    u64 filterShaderHash;
    bool invertShaderFilter;

    u64 highlightShaderHash;

    bool freezeFrame;
    bool outputFPS;
};
} // namespace rainfall::dev

namespace rainfall::dev {

void tweakerInit();
void tweakerShutdown();
void tweakerReset();

GXOverrides* tweakerGetOverrides();

bool tweakerShouldSkipDraw(u64 shaderHash);
void tweakerApplyRenderState(gpu::RenderState* rs, u64 shaderHash);
void tweakerApplyTextures(void** texBindings, u8 numBindings);

} // namespace rainfall::dev

#else

namespace rainfall::dev {

static inline void tweakerInit() {}
static inline void tweakerShutdown() {}
static inline void tweakerReset() {}

} // namespace rainfall::dev

#endif

#endif
