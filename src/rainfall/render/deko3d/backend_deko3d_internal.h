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


namespace rainfall::deko {
inline constexpr u32 kDrawUniformStreamSize = (32u * 1024u * 1024u);
inline constexpr u32 kFrameUniformStreamSize = (gpu::kUniformBufferSize + (512u * 1024u));
inline constexpr int kMaxDrawInstances = gpu::kMaxDrawInstances;
} // namespace rainfall::deko

struct NWindow;
void deko3dGraphicsInitialize(NWindow* window, u32 width, u32 height);
void deko3dGraphicsUpdate();
void deko3dGraphicsShutdown();


namespace rainfall::deko3d {
void efbNoteIsCtf(const void* destPtr, u8 isCtf);
int  efbIsCtfDest(const void* destPtr);

gpu::Handle efbGetOrCreate(const void* destPtr, u16 w, u16 h, u8 isDepth);
void textureFlushUploads();
void textureStagingReset();
/* Release texture images retired by a completed frame. Must only be called
 * after the frame fence has been waited. */
void textureFlushDeferredDestroy();
bool lookupTextureImage(u32 textureIndex, DkImage* outImage);
bool lookupTextureExtents(u32 textureIndex, u16* outWidth, u16* outHeight,
                                 u8* outMipLevels);
/* Box-filter levels 1..N-1 from level 0 via the 2D engine. */
void generateTextureMipChain(DkCmdBuf cmdbuf, u32 textureIndex);
u32 registerTransientImageDescriptor(const DkImage* image, bool isDepth);
u32 getDefaultSamplerIndex();

void resetPersistentVertices(void* state);

void flushPersistentVertexUploads();
void backendBootstrapInit();
void backendBootstrapShutdown();
void invalidateCachedDrawState();
void invalidateRasterStateAfterPass();
void invalidateFlushTextureCache();
void prepareUniformStreamsForFrame(gpu::FrameData* frame);
void signalUniformStreamFences(DkCmdBuf cmdbuf);
void backendSetupVertexAttribs();
void setInstancingAllowed(bool isAllowed);
void setGameBase(float w, float h);
void prepareDrawCommandRange(gpu::FrameData* frame, u32 startCmd, u32 endCmd);
DkGpuAddr resolveVertexBufferAddr(u64 vertexBufferHandle, u32* outSize);
void flushDrawCommandRangeInternal(DkGpuAddr defaultVertexAddr, u32 defaultVertexSize,
                                           struct gpu::FrameData* frame,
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
void deko3dShaderFlushDiskCache();

