#pragma once

#include "dolphin/types.h"

struct SDL_GPUDevice;
struct SDL_Window;

namespace rainfall {
struct SplashConfig {
    f32  durationSec;
    f32  fadeInSec;
    f32  fadeOutSec;
    u32  raindropCount;
    u8   skipSplash;
    u8   precompileShaders;
    u8   _pad[2];
};
} // namespace rainfall

namespace rainfall::splash {

SplashConfig defaultConfig(void);

} // namespace rainfall::splash

namespace rainfall {
struct PerfResult {
    f32  avgFrameTimeMs;
    f32  maxFrameTimeMs;
    u32  totalFrames;
    u32  suggestedScale;
};
} // namespace rainfall

namespace rainfall::splash {

PerfResult run(struct SDL_GPUDevice* device, struct SDL_Window* window,
                          const SplashConfig* config);

} // namespace rainfall::splash

