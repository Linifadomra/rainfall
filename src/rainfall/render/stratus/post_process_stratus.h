#pragma once

#include <stratus/stratus.h>
#include "dolphin/types.h"

namespace rainfall::postprocess {
bool stratusRegisterEffect(u32 slotIndex, const char* hlslSource, const char* name,
                           bool includeHud);
void stratusUnregisterEffect(u32 slotIndex);
}  // namespace rainfall::postprocess

namespace rainfall::stratusgpu {

enum class PostProcessStage {
    Scene,
    Frame,
    Everything,
};

void postProcessInit(stratus::Device& device, const char* cacheDirectory);
void postProcessShutdown();
void postProcessSnapshot();
void postProcessResize();
stratus::TextureHandle postProcessRun(stratus::CommandList& commands, stratus::TextureHandle color,
                                      stratus::TextureHandle depth, uint32_t width,
                                      uint32_t height, PostProcessStage stage);

}  // namespace rainfall::stratusgpu
