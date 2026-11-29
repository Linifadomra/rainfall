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

void tweakerInit(void);
void tweakerShutdown(void);
void tweakerReset(void);

GXOverrides* tweakerGetOverrides(void);

bool tweakerShouldSkipDraw(u64 shaderHash);
void tweakerApplyRenderState(gpu::RenderState* rs, u64 shaderHash);
void tweakerApplyTextures(void** texBindings, u8 numBindings);

} // namespace rainfall::dev

#else

namespace rainfall::dev {

static inline void tweakerInit(void) {}
static inline void tweakerShutdown(void) {}
static inline void tweakerReset(void) {}

} // namespace rainfall::dev

#endif

#endif
