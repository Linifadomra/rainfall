#pragma once

#include "dolphin/types.h"
#ifdef __vita__
#include <vitaGL.h>
#else
#include <glad/glad.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

void rfPostProcessGLInit(void);
void rfPostProcessGLShutdown(void);
bool rfPostProcessGLRegisterEffect(u32 slotIndex, const char* hlslSource, u32 uniformDataSize, u32 flags);
void rfPostProcessGLUnregisterEffect(u32 slotIndex);
bool rfPostProcessGLExecute(GLuint resolveColorTex,
                            GLuint resolveDepthTex,
                            u32 renderW, u32 renderH,
                            GLuint* outColorTex);
void rfPostProcessGLOnResize(u32 newW, u32 newH);

#ifdef __cplusplus
}
#endif
