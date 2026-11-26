#pragma once

#include "dolphin/types.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/gpu/gpu.h"
#include "deko3d_context.h"

#include "compiler_iface.h"

#include <deko3d.h>

namespace rainfall::deko3d {
inline DkImageRect dkImageRect2D(u32 x, u32 y, u32 w, u32 h) {
    return DkImageRect{x, y, 0u, w, h, 1u};
}
} // namespace rainfall::deko3d


#define RF_DEKO3D_DRAW_UNIFORM_STREAM_SIZE (32u * 1024u * 1024u)
#define RF_DEKO3D_FRAME_UNIFORM_STREAM_SIZE (RF_GPU_UNIFORM_BUFFER_SIZE + (512u * 1024u))
#define RF_DEKO3D_MAX_DRAW_INSTANCES RF_GPU_MAX_DRAW_INSTANCES

struct NWindow;
void deko3dGraphicsInitialize(NWindow* window, u32 width, u32 height);
void deko3dGraphicsUpdate(void);
void deko3dGraphicsShutdown(void);

extern "C" {
void deko3d_efbNoteIsCtf(const void* destPtr, u8 isCtf);
int  deko3d_efbIsCtfDest(const void* destPtr);

RFGPUHandle deko3d_efbGetOrCreate(const void* destPtr, u16 w, u16 h, u8 isDepth);
void deko3d_textureFlushUploads(void);
void deko3d_textureStagingReset(void);
/* Release texture images retired by a completed frame. Must only be called
 * after the frame fence has been waited. */
void deko3d_textureFlushDeferredDestroy(void);
bool deko3d_lookupTextureImage(u32 textureIndex, DkImage* outImage);
bool deko3d_lookupTextureExtents(u32 textureIndex, u16* outWidth, u16* outHeight,
                                 u8* outMipLevels);
/* Box-filter levels 1..N-1 from level 0 via the 2D engine. */
void deko3d_generateTextureMipChain(DkCmdBuf cmdbuf, u32 textureIndex);
u32 deko3d_registerTransientImageDescriptor(const DkImage* image, bool isDepth);
u32 deko3d_getDefaultSamplerIndex(void);

void deko3d_resetPersistentVertices(void* state);
}

namespace rainfall::deko3d {
void flushPersistentVertexUploads(void);
void backendBootstrapInit(void);
void backendBootstrapShutdown(void);
void invalidateCachedDrawState(void);
void invalidateRasterStateAfterPass(void);
void invalidateFlushTextureCache(void);
void prepareUniformStreamsForFrame(RFGPUFrameData* frame);
void signalUniformStreamFences(DkCmdBuf cmdbuf);
void backendSetupVertexAttribs(void);
void setInstancingAllowed(bool isAllowed);
void setGameBase(float w, float h);
void prepareDrawCommandRange(RFGPUFrameData* frame, u32 startCmd, u32 endCmd);
DkGpuAddr resolveVertexBufferAddr(u64 vertexBufferHandle, u32* outSize);
void flushDrawCommandRangeInternal(DkGpuAddr defaultVertexAddr, u32 defaultVertexSize,
                                           struct RFGPUFrameData* frame,
                                           u32 startCmd, u32 endCmd,
                                           int winVpX, int winVpY,
                                           int winVpW, int winVpH);
} // namespace rainfall::deko3d


bool deko3dCompileShaderToDk(DkMemBlock codeMemBlock,
                             uint32_t* codeMemOffset,
                             DkShader* outShader,
                             pipeline_stage stage,
                             const char* glsl);
void deko3dShaderSetCacheDir(const char* dir);
void deko3dShaderFlushDiskCache(void);

