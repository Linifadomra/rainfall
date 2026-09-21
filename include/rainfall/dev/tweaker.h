#pragma once

#ifndef RF_DEV_TWEAKER_H
#define RF_DEV_TWEAKER_H

#include "dolphin/types.h"
#include "rainfall/render/gx_internal/state.h"
#include "rainfall/render/gpu/gpu.h"

#ifdef __cplusplus
extern "C" {
#endif

#if RAINFALL_DEV_MODE

typedef struct RFDevGXOverrides {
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
} RFDevGXOverrides;

void rfDevTweakerInit(void);
void rfDevTweakerShutdown(void);
void rfDevTweakerReset(void);

RFDevGXOverrides* rfDevTweakerGetOverrides(void);

bool rfDevTweakerShouldSkipDraw(u64 shaderHash);
void rfDevTweakerApplyRenderState(RFGPURenderState* rs, u64 shaderHash);
void rfDevTweakerApplyTextures(void** texBindings, u8 numBindings);

#else

static inline void rfDevTweakerInit(void) {}
static inline void rfDevTweakerShutdown(void) {}
static inline void rfDevTweakerReset(void) {}

#endif

#ifdef __cplusplus
}
#endif

#endif
