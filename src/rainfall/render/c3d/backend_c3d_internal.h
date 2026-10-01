#pragma once

#include "dolphin/types.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/gpu/gpu.h"

#define RF_C3D_SCREEN_W 400
#define RF_C3D_SCREEN_H 240
#define RF_C3D_EFB_MAX_DIM 1024u

#define RF_C3D_EFB_SRC_W 608.0f
#define RF_C3D_EFB_SRC_H 448.0f

#ifdef __cplusplus
extern "C" {
#endif

typedef struct RFC3DEfbRect {
    u16 dstW;
    u16 dstH;
    s32 fxStart;
    s32 fxStep;
    s32 fyStart;
    s32 fyStep;
    u8  boxFilter;
    u8  isIntensity;
    u8  hasAlpha;
    u8  isDepth;
} RFC3DEfbRect;

#define RF_C3D_EFB_MODE_NONE 0
#define RF_C3D_EFB_MODE_LUMA 1
#define RF_C3D_EFB_MODE_RED  2

typedef struct RFC3DEFBFrameStats {
    u32 copies;
    u32 captured;
    u32 skippedUnsampled;
    u32 gpuColorBlits;
    u32 gpuIntensityBlits;
    u32 gpuDepthBlits;
    u32 cpuCaptures;
    u32 cpuCaptureTexels;
    u32 cpuCaptureBytes;
    u32 gpuDrains;
    u32 splits;
    u32 restrides;
    u32 liveEntries;
    u32 liveBytes;
    u32 liveVramBytes;
    u32 retiredPending;
    u32 createFailures;
    u32 scalePercent;
} RFC3DEFBFrameStats;

u16 rfC3DEfbPotDim(u16 v);
u16 rfC3DEfbScaledDim(u16 gxDim, float scale);
void rfC3DEFBInvalidateScratch(void);
void rfC3DFogForceDisable(void);
void rfC3DSetVertexFogEnabled(int on);

u32 rfC3DEfbMortonIndex(u32 x, u32 y);

u32 rfC3DEfbTileIndex(u16 potW, u32 dx, u32 dy);

int rfC3DEfbIsIntensity(const RFGPUEFBCopyCmd* cmd);
int rfC3DEfbIntensityMode(const RFGPUEFBCopyCmd* cmd);
int rfC3DEfbIntensityHasAlpha(const RFGPUEFBCopyCmd* cmd);
u32 rfC3DEfbChannelEncode(u32 rgba, int mode, int hasAlpha);

bool rfC3DEfbRectBuild(const RFGPUEFBCopyCmd* cmd, u16 dstW, u16 dstH,
                       RFC3DEfbRect* out);

void rfC3DEfbRectMap(const RFC3DEfbRect* rect, u32 dx, u32 dy,
                     int fbW, int fbH, int* outFx, int* outFy);

void rfC3DEfbBlitUV(const RFGPUEFBCopyCmd* cmd, u16 fbW, u16 fbH,
                    float out[4]);

u32 rfC3DEfbIntensityEncode(u32 rgba, int hasAlpha);

u32 rfC3DEfbDepthEncode(u32 picaRaw, u8 dstFmt);

bool rfC3DEfbDepthCopyOptimized(const RFC3DEfbRect* rect, const u32* dsrc,
                                u32* texData, u16 fbW, u16 fbH,
                                u8 dstFmt);

#ifdef __cplusplus
}
#endif

#ifdef __3DS__

#define RF_CTRU_COMPAT_CITRO3D
#include <rainfall/platform/ctru_compat.h>

#if defined(N3DS_PROFILE_O3DS)
#define RF_C3D_RING_BUFFER_SIZE    (3u * 1024u * 1024u)
#define RF_C3D_UNIFORM_BUFFER_SIZE (1u * 1024u * 1024u)
#else
#define RF_C3D_RING_BUFFER_SIZE    (6u * 1024u * 1024u)
#define RF_C3D_UNIFORM_BUFFER_SIZE (2u * 1024u * 1024u)
#endif
#if defined(N3DS_PROFILE_O3DS)
#define RF_C3D_MAX_DRAW_COMMANDS   4096u
#else
#define RF_C3D_MAX_DRAW_COMMANDS   8192u
#endif

#ifndef RF_C3D_TEX_EVICT_FLOOR
#define RF_C3D_TEX_EVICT_FLOOR (6u * 1024u * 1024u)
#endif
#ifndef RF_C3D_TEX_EVICT_CEIL
#define RF_C3D_TEX_EVICT_CEIL (8u * 1024u * 1024u)
#endif
#ifndef RF_C3D_TEX_VRAM_RESERVE
#define RF_C3D_TEX_VRAM_RESERVE (2u * 1024u * 1024u)
#endif
#ifndef RF_C3D_MAX_TEX_STAGING
#define RF_C3D_MAX_TEX_STAGING 256u
#endif
#ifndef RF_C3D_PERSISTENT_VERTEX_BUDGET
#define RF_C3D_PERSISTENT_VERTEX_BUDGET (8u * 1024u * 1024u)
#endif
#ifndef RF_C3D_PERSISTENT_INDEX_BUDGET
#define RF_C3D_PERSISTENT_INDEX_BUDGET (4u * 1024u * 1024u)
#endif

struct RFC3DTexture {
    C3D_Tex tex;
    float uScale;
    float vScale;
    u16 origW;
    u16 origH;
    u32 lastUsedEpoch;
    u32 registrySlot;
    u8 inVram;
};

struct RFC3DShaderProgram {
    DVLB_s* dvlb;
    shaderProgram_s program;
    s8 locProjection;
    s8 locModelView;
    s8 locUvScale;
    s8 locUvScale1;
    s8 locBones;
    s8 locMatCol;
    s8 locAmbCol;
    s8 locCfgA;
    s8 locCfgB;
    s8 locCfgC;
    s8 locLights;
    s8 locTexGen;
    s8 locTgCfg;
    s8 locFogOn;
    s8 locLightOn;
    s8 locTg1On;
    s8 locTg2On;
    s8 locLightLoop;
    u8 maxLights;
    bool valid;
};

bool rfC3DShaderProgramsInit(void);
void rfC3DShaderProgramsShutdown(void);
RFC3DShaderProgram* rfC3DGetBasicProgram(void);
RFC3DShaderProgram* rfC3DGetSkinnedProgram(void);

bool rfC3DTexturesInit(void);
void rfC3DTexturesShutdown(void);
void rfC3DFogRampShutdown(void);
RFC3DTexture* rfC3DGetWhiteTexture(void);
RFC3DTexture* rfC3DGetGrayTexture(void);
RFC3DTexture* rfC3DTextureCreateInternal(u16 width, u16 height,
                                         const u8* rgbaData, int numLevels);
void rfC3DTextureDestroyInternal(RFC3DTexture* tex);
void rfC3DTextureFreeRetired(void);
void rfC3DTextureBeginFrame(void);
void rfC3DTextureMarkUsed(RFC3DTexture* tex);
u32 rfC3DTextureEvictOverBudget(void);
void rfC3DTextureNoteCreateFailure(u32 bytes);
void rfC3DGetTextureMemoryStats(u32* liveCount, u32* liveBytes, u32* retiredCount,
                                u32* retiredBytes, u32* createFailCount,
                                u32* createFailBytes, u32* linearFree, u32* vramFree);
u32 rfC3DTextureEvictedLastFrame(void);
void rfC3DTextureTrackAllocation(RFC3DTexture* tex);
bool rfC3DTextureVramFits(u32 bytes);
void rfC3DTextureRetireStaging(void* staging);
void rfC3DApplySamplerToTexture(RFC3DTexture* tex,
                                u8 wrapS, u8 wrapT, u8 minFilter, u8 magFilter);
u32 rfC3DTextureLiveCount(void);
u32 rfC3DTextureLiveBytes(void);

RFC3DTexture* rfC3DEFBGetSharedTexture(void);
void rfC3DEFBGetFrameStats(RFC3DEFBFrameStats* out);
int rfC3DEFBFrameIsDiscardable(const RFGPUFrameData* frame);
int rfC3DEFBIsEFBTexture(const RFC3DTexture* tex);
void rfC3DEFBInit(void);
void rfC3DEFBBeginFrame(const RFGPUFrameData* frame);
void rfC3DEFBFreeRetired(void);
void rfC3DEFBReserveQueue(void);
void rfC3DEFBShutdown(void);
RFC3DTexture* rfC3DEFBLookupColorTexture(const void* destPtr, u16 w, u16 h);
int rfC3DEFBIsKnownDest(const void* destPtr);
int rfC3DEFBSourceIsColorEFB(const void* sourceData);
void rfC3DEFBCaptureColor(const RFGPUEFBCopyCmd* cmd,
                         void* colorBuf, u16 fbW, u16 fbH);
void rfC3DEFBCaptureColorRT(const RFGPUEFBCopyCmd* cmd, void* srcRenderTarget);
void rfC3DEFBSetColorGPU(int on);
void rfC3DEFBCaptureDepth(const RFGPUEFBCopyCmd* cmd,
                         void* depthBuf, u16 fbW, u16 fbH);
void rfC3DEFBCleanup(void);
void rfC3DEFBReclaimStale(void);

void rfC3DBuildProjection(C3D_Mtx* out, const float projGX[16]);
void rfC3DLoadMtx(C3D_Mtx* out, const float src[16]);

void rfC3DFlushDrawCommandRangeInternal(RFGPUFrameData* frame,
                                        u32 startCmd, u32 endCmd,
                                        bool indicesReady = true);
void rfC3DSetRouteTargets(void* screenTarget, void* offscreenTarget);
void rfC3DBeginOffscreenFrame(void);
void rfC3DBeginKickFrame(void);
bool rfC3DLastFlushEndedOffscreen(void);
void rfC3DInvalidateCachedDrawState(void);
bool rfC3DTevWriteStage(int id, const C3D_TexEnv* env);
void rfC3DTevSetAlphaTest(bool enable, GPU_TESTFUNC func, int ref);
u8* rfC3DResolvePersistentVertexBase(u64 vertexBufferHandle);
void rfC3DDestroyPersistentVertexPages(void);
void rfC3DReclaimDeadPersistentPages(void);
void rfC3DGetPersistentPageStats(u32* vertexBytes, u32* vertexLiveBytes, u32* vertexDeadBytes,
                                 u32* indexBytes, u32* indexLiveBytes, u32* indexDeadBytes,
                                 u32* retiredBytes);
u32 rfC3DGetSkippedPrimCount(void);
bool rfC3DPrepareIndices(RFGPUFrameData* frame);
void rfC3DShutdownIndices(void);
u32 rfC3DIndexBytesUsed(void);
u32 rfC3DIndexBytesPeak(void);
const u16* rfC3DNativeIndices(u32 commandIndex);

#endif
