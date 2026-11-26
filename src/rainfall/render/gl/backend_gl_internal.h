#pragma once

#include "dolphin/types.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/gpu/gpu.h"

#define RF_GL_DRAW_UNIFORM_STREAM_SIZE (32 * 1024 * 1024)
#define RF_GL_INST_UNIFORM_STREAM_SIZE (4 * 1024 * 1024)
#define RF_GL_FRAME_UNIFORM_STREAM_SIZE (RF_GPU_UNIFORM_BUFFER_SIZE + (512 * 1024))
#define RF_GL_MAX_DRAW_INSTANCES RF_GPU_MAX_DRAW_INSTANCES
#define RF_GL_GLSL_VERSION "#version 330 core\n"

extern "C" {
void gl_efbNoteIsCtf(const void* destPtr, u8 isCtf);
int  gl_efbIsCtfDest(const void* destPtr);

RFGPUHandle gl_efbGetOrCreate(const void* destPtr, u16 w, u16 h, u8 isDepth);
void gl_efbComputeCap(u8 isDepth, u16 w, u16 h, u16* outW, u16* outH);
void gl_textureFlushUploads();

void gl_resetPersistentVertices(void* state);
void rfGLPipelineSetShaderCacheDir(const char* dir);
void rfGLPipelineSetGameBase(float w, float h);
void rfGLBackendBootstrapInit(void);
bool rfGLReversedDepthActive(void);
void rfGLBackendBootstrapShutdown(void);
bool rfGLAcquireContext(void);
bool rfGLTryAcquireContext(void);
void rfGLReleaseContext(void);
bool rfGLIsContextHeld(void);
void rfGLFlushDeferredTextureCreates(void);
void rfGLInvalidateCachedDrawState(void);
void rfGLInvalidateRasterStateAfterPass(void);
void rfGLInvalidateFlushTextureCache(void);
void rfGLPrepareUniformStreamsForFrame(RFGPUFrameData* frame);
unsigned int rfGLResolveVertexArrayHandle(u64 vertexBufferHandle);
unsigned int rfGLResolveVertexBufferHandle(u64 vertexBufferHandle);
void rfGLSetInstancingAllowed(bool isAllowed);
void rfGLPrepareDrawCommandRange(RFGPUFrameData* frame, u32 startCmd, u32 endCmd);
int  rfGLDrawRangeSamplesSceneDepth(const RFGPUFrameData* frame, u32 startCmd, u32 endCmd);
unsigned int rfGLGetSceneDepthSnapshot(void);
void rfGLFlushDrawCommandRangeInternal(unsigned int vertexBuffer,
                                        unsigned int vertexArray,
                                        struct RFGPUFrameData* frame,
                                        u32 startCmd, u32 endCmd,
                                        int winVpX, int winVpY,
                                        int winVpW, int winVpH);
}
