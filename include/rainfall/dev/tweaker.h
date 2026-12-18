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
    bool forceNoDepthTest;
    bool forceNoCull;
    bool forceNoAlphaTest;

    s32 outputView;
    s32 filterMode;
    f32 lodBias;
    s32 anisoOverride;

    s32 stopAfterDraw;
    s32 onlyDraw;

    bool replaceTexturesCheckerboard;
    bool replaceTexturesUVGradient;

    s32 overrideBlendSrc;
    s32 overrideBlendDst;
    s32 overrideDepthFunc;
    s32 overrideCullMode;

    bool freezeFrame;
    bool outputFPS;
};
} // namespace rainfall::dev

namespace rainfall::dev {

void tweakerInit();
void tweakerShutdown();
void tweakerReset();

GXOverrides* tweakerGetOverrides();

bool tweakerShouldSkipDraw();
u8 tweakerTextureDebugMode();
u8 tweakerOutputDebugMode();
bool tweakerForcesNoAlphaTest();
u32 tweakerShaderKey();
bool tweakerChangesSampling();
void tweakerApplyRenderState(gpu::RenderState* rs);
void tweakerApplyBindings(gpu::TexBinding* bindings, u8 numBindings);

} // namespace rainfall::dev

#else

namespace rainfall::dev {

static inline void tweakerInit() {}
static inline void tweakerShutdown() {}
static inline void tweakerReset() {}

} // namespace rainfall::dev

#endif

#endif
