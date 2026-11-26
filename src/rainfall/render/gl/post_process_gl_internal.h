#pragma once

#include "dolphin/types.h"
#include <glad/glad.h>


namespace rainfall::postprocess {
void glInit(void);
void glShutdown(void);
bool glRegisterEffect(u32 slotIndex, const char* hlslSource, u32 uniformDataSize, u32 flags);
void glUnregisterEffect(u32 slotIndex);
bool glExecute(GLuint resolveColorTex,
                            GLuint resolveDepthTex,
                            u32 renderW, u32 renderH,
                            GLuint* outColorTex);
void glOnResize(u32 newW, u32 newH);
} // namespace rainfall::postprocess


