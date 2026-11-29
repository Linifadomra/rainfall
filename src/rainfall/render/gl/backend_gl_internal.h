#pragma once

#include "dolphin/types.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/gpu/gpu.h"

#define RF_GL_DRAW_UNIFORM_STREAM_SIZE (32 * 1024 * 1024)
#define RF_GL_INST_UNIFORM_STREAM_SIZE (4 * 1024 * 1024)
#define RF_GL_FRAME_UNIFORM_STREAM_SIZE (RF_GPU_UNIFORM_BUFFER_SIZE + (512 * 1024))
#define RF_GL_MAX_DRAW_INSTANCES RF_GPU_MAX_DRAW_INSTANCES
#define RF_GL_GLSL_VERSION "#version 330 core\n"


namespace rainfall::gl {
void efbNoteIsCtf(const void* destPtr, u8 isCtf);
int  efbIsCtfDest(const void* destPtr);

gpu::Handle efbGetOrCreate(const void* destPtr, u16 w, u16 h, u8 isDepth);
void efbComputeCap(u8 isDepth, u16 w, u16 h, u16* outW, u16* outH);
void textureFlushUploads();

void resetPersistentVertices(void* state);

void pipelineSetShaderCacheDir(const char* dir);
void pipelineSetGameBase(float w, float h);
void backendBootstrapInit(void);
bool reversedDepthActive(void);
void backendBootstrapShutdown(void);
bool acquireContext(void);
bool tryAcquireContext(void);
void releaseContext(void);
bool isContextHeld(void);
void flushDeferredTextureCreates(void);
void invalidateCachedDrawState(void);
void invalidateRasterStateAfterPass(void);
void invalidateFlushTextureCache(void);
void prepareUniformStreamsForFrame(gpu::FrameData* frame);
unsigned int resolveVertexArrayHandle(u64 vertexBufferHandle);
unsigned int resolveVertexBufferHandle(u64 vertexBufferHandle);
void setInstancingAllowed(bool isAllowed);
void prepareDrawCommandRange(gpu::FrameData* frame, u32 startCmd, u32 endCmd);
int drawRangeSamplesSceneDepth(const gpu::FrameData* frame, u32 startCmd, u32 endCmd);
unsigned int getSceneDepthSnapshot(void);
void flushDrawCommandRangeInternal(unsigned int vertexBuffer,
                                        unsigned int vertexArray,
                                        struct gpu::FrameData* frame,
                                        u32 startCmd, u32 endCmd,
                                        int winVpX, int winVpY,
                                        int winVpW, int winVpH);
} // namespace rainfall::gl

