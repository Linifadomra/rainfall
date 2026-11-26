#pragma once

#include "dolphin/types.h"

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

namespace rainfall::splash {

RFSplashConfig defaultConfig(void);

} // namespace rainfall::splash

typedef struct RFPerfResult {
    f32  avgFrameTimeMs;
    f32  maxFrameTimeMs;
    u32  totalFrames;
    u32  suggestedScale;
} RFPerfResult;

namespace rainfall::splash {

RFPerfResult run(struct SDL_GPUDevice* device, struct SDL_Window* window,
                          const RFSplashConfig* config);

} // namespace rainfall::splash

