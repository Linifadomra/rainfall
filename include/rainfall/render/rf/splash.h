#pragma once

#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

struct SDL_GPUDevice;
struct SDL_Window;

typedef struct RFSplashConfig {
    f32  durationSec;
    f32  fadeInSec;
    f32  fadeOutSec;
    u32  raindropCount;
    u8   skipSplash;
    u8   precompileShaders;
    u8   _pad[2];
} RFSplashConfig;

RFSplashConfig rfSplashDefaultConfig(void);

typedef struct RFPerfResult {
    f32  avgFrameTimeMs;
    f32  maxFrameTimeMs;
    u32  totalFrames;
    u32  suggestedScale;
} RFPerfResult;

RFPerfResult rfSplashRun(struct SDL_GPUDevice* device, struct SDL_Window* window,
                          const RFSplashConfig* config);

#ifdef __cplusplus
}
#endif
