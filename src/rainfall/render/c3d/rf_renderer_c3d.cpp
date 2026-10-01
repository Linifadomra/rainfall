#ifdef __3DS__

#include "rainfall/render/backend.h"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/texture/texture_cache.h"
#include "rainfall/window.h"
#include "rainfall/render/c3d_diag.h"
#include "rainfall/render/gpu/rf_overflow_log.h"
#include "backend_c3d_internal.h"
#include "backend_c3d.h"

#define RF_CTRU_COMPAT_CITRO3D
#include <rainfall/platform/ctru_compat.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <atomic>

extern std::atomic<unsigned int> g_rfRenderThreadFramesDone;

void rfC3DResolveMemoBeginFrame(void);
void rfC3DResetTextureFrameStats(void);
void rfC3DGetTextureFrameStats(u32* tev, u32* requested, u32* resolved, u32* fallback,
                               u32* graySkipped, u32* direct, u32* invalid, u32* cacheMiss,
                               u32* cacheMissFormat);
void rfC3DGetDrawDbgStats(u32* total, u32* cfg, u32* tevNull, u32* bigVtx);
void rfC3DGetDrawSkipStats(u32* seen, u32* vtx0, u32* noIdx, u32* cull, u32* nonTri);
void rfC3DGetBigDrawInfo(float* vp, float* sc, u32* mapVp, u32* ortho,
                         float* v0, float* clipYZW, u32* depth);
void rfC3DGetBigDrawProjZW(float* out8);
void rfC3DGetBigDrawLight(u32* lightMask, u32* vColor);
void rfC3DGetBigDrawVtx(u32* vOff, float* triArea, u32* reached, u32* idxPhys, u32* vtxPhys);
void rfC3DApplyPersistentVertexResetIfPending(void);
void rfC3DTevGetCounters(u64* translations, u64* applies);
void rfC3DTextureGetCreateTotals(u64* count, u64* bytes);

#define RF_C3D_CMDBUF_BYTES (C3D_DEFAULT_CMDBUF_SIZE * 8)

#define RF_C3D_DISPLAY_TRANSFER_FLAGS \
    (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
     GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | \
     GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
     GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

static bool                s_initialized = false;
static RFBackendInitParams s_initParams  = {};
static void (*s_getClearColor)(float*, float*, float*, float*) = nullptr;

static RFWindow          s_window;
static C3D_RenderTarget* s_topTarget       = nullptr;
static C3D_RenderTarget* s_offscreenTarget = nullptr;
static RFGPUFrameData    s_frame     = {};

static float* s_cpuDepthBuffer = nullptr;

static u32 s_lastDrawCount     = 0;
static u32 s_lastPreMergeCount = 0;
static u32 s_lastVertexBytes   = 0;

extern "C" u32 g_rfC3DSubmitCommands = 0;
extern "C" u32 g_rfC3DSubmitBytes    = 0;
extern "C" u32 g_rfC3DSubmitsIssued  = 0;
extern "C" u32 g_rfC3DSubmitsDone    = 0;
extern "C" u32 g_rfC3DSplitsIssued   = 0;

static void rfC3DSnapshotFrameClearColor(RFGPUFrameData* frameData) {
    if (!frameData) return;

    float clearR = 0.0f;
    float clearG = 0.0f;
    float clearB = 0.0f;
    float clearA = 1.0f;
    if (s_getClearColor) {
        s_getClearColor(&clearR, &clearG, &clearB, &clearA);
    }
    rainfall::frame::setClearColor(frameData, clearR, clearG, clearB, clearA);
}

static u32 rfC3DPackClearColor(const float rgba[4]) {
    u32 packed = 0;
    for (int i = 0; i < 4; i++) {
        float v = rgba[i];
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        packed |= ((u32)(v * 255.0f + 0.5f)) << (24 - i * 8);
    }
    return packed;
}

static u32   s_diagEnabled          = 0;
static u32   s_diagPresentMode      = RF_C3D_PRESENT_BLOCKING;
static u32   s_diagRingDoubleBuffer = 0;
static u32   s_diagVertexFog        = 1;
static u32   s_diagTextureEvict     = 0;
static u32   s_diagPageReclaim      = 0;
static u32   s_diagFrameSkipMode    = RF_C3D_FRAMESKIP_OFF;
static u64   s_diagBeginWaitTicks   = 0;
static u64   s_diagFrameEndTicks    = 0;
static float s_diagGpuMs            = 0.0f;
static float s_diagCpuMs            = 0.0f;
static u32   s_diagPresentSkipped   = 0;
static u32   s_diagRingIndex        = 0;
static u32   s_diagRingSplit        = 0;
static u32   s_diagRingGrowths      = 0;
static u32   s_diagRingHighWater    = 0;
static u8*   s_ringBase             = nullptr;
static u32   s_ringBaseCapacity     = 0;
static u8*   s_ringOrphan           = nullptr;
static RFC3DProfileTotals s_profile  = {};

static void rfC3DAdoptVertexRing(RFGPUFrameData* frameData) {
    s_ringBase         = frameData->cpuBuffer;
    s_ringBaseCapacity = frameData->cpuBufferCapacity;
    s_diagRingSplit    = 0;
    s_diagRingIndex    = 0;
}

static void rfC3DUpdateVertexRing(RFGPUFrameData* frameData) {
    if (!s_ringBase) rfC3DAdoptVertexRing(frameData);
    const u32  half   = s_ringBaseCapacity / 2u;
    const bool whole  = frameData->cpuBuffer == s_ringBase &&
                        frameData->cpuBufferCapacity == s_ringBaseCapacity;
    const bool inHalf = s_diagRingSplit && frameData->cpuBufferCapacity == half &&
                        frameData->cpuBuffer == s_ringBase + s_diagRingIndex * half;
    if (!whole && !inHalf) {
        s_diagRingGrowths++;
        if (s_diagRingSplit && s_diagRingIndex == 1u && !s_ringOrphan) s_ringOrphan = s_ringBase;
        rfC3DAdoptVertexRing(frameData);
    }
    if (s_diagRingDoubleBuffer && s_ringBaseCapacity >= 2u * RF_GPU_FIXED_VERTEX_STRIDE) {
        const u32 next = s_diagRingSplit ? (s_diagRingIndex ^ 1u) : 1u;
        frameData->cpuBuffer         = s_ringBase + next * (s_ringBaseCapacity / 2u);
        frameData->cpuBufferCapacity = s_ringBaseCapacity / 2u;
        s_diagRingIndex = next;
        s_diagRingSplit = 1;
    } else if (s_diagRingSplit) {
        frameData->cpuBuffer         = s_ringBase;
        frameData->cpuBufferCapacity = s_ringBaseCapacity;
        s_diagRingIndex = 0;
        s_diagRingSplit = 0;
    }
}

static void rfC3DRestoreVertexRing(RFGPUFrameData* frameData) {
    if (s_ringBase && s_diagRingSplit) {
        frameData->cpuBuffer         = s_ringBase;
        frameData->cpuBufferCapacity = s_ringBaseCapacity;
    }
    if (s_ringOrphan) {
        linearFree(s_ringOrphan);
        s_ringOrphan = nullptr;
    }
    s_ringBase         = nullptr;
    s_ringBaseCapacity = 0;
    s_diagRingSplit    = 0;
    s_diagRingIndex    = 0;
}

extern "C" void rfC3DDiagSetEnabled(uint32_t enabled) {
    s_diagEnabled = enabled ? 1u : 0u;
}

extern "C" void rfC3DDiagSetPresentMode(uint32_t mode) {
    s_diagPresentMode = mode < RF_C3D_PRESENT_MODE_COUNT ? mode : RF_C3D_PRESENT_BLOCKING;
}

extern "C" uint32_t rfC3DDiagPresentMode(void) {
    return s_diagPresentMode;
}

extern "C" void rfC3DDiagSetRingDoubleBuffer(uint32_t enabled) {
    s_diagRingDoubleBuffer = enabled ? 1u : 0u;
}

extern "C" uint32_t rfC3DDiagRingDoubleBuffer(void) {
    return s_diagRingDoubleBuffer;
}

extern "C" void rfC3DDiagSetVertexFog(uint32_t enabled) {
    s_diagVertexFog = enabled ? 1u : 0u;
    rfC3DSetVertexFogEnabled((int)s_diagVertexFog);
}

extern "C" uint32_t rfC3DDiagVertexFog(void) {
    return s_diagVertexFog;
}

extern "C" void rfC3DDiagSetTextureEvict(uint32_t enabled) {
    s_diagTextureEvict = enabled ? 1u : 0u;
}

extern "C" uint32_t rfC3DDiagTextureEvict(void) {
    return s_diagTextureEvict;
}

extern "C" void rfC3DDiagSetPageReclaim(uint32_t enabled) {
    s_diagPageReclaim = enabled ? 1u : 0u;
}

extern "C" uint32_t rfC3DDiagPageReclaim(void) {
    return s_diagPageReclaim;
}

extern "C" void rfC3DDiagSetFrameSkipMode(uint32_t mode) {
    s_diagFrameSkipMode = mode < RF_C3D_FRAMESKIP_MODE_COUNT ? mode : RF_C3D_FRAMESKIP_OFF;
}

extern "C" uint32_t rfC3DDiagFrameSkipMode(void) {
    return s_diagFrameSkipMode;
}

extern "C" void rfC3DDiagGetStats(RFC3DDiagStats* out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->beginWaitTicks   = s_diagBeginWaitTicks;
    out->frameEndTicks    = s_diagFrameEndTicks;
    out->gpuMs            = s_diagGpuMs;
    out->cpuMs            = s_diagCpuMs;
    out->presentSkipped   = s_diagPresentSkipped;
    out->ringDoubleBuffer = s_diagRingDoubleBuffer;
    out->ringSplit        = s_diagRingSplit;
    out->ringIndex        = s_diagRingIndex;
    out->ringCapacity     = s_frame.cpuBufferCapacity;
    out->ringHighWater    = s_diagRingHighWater;
    out->ringGrowths      = s_diagRingGrowths;
    out->drawCount        = g_rfRenderState.lastDrawCount;
    out->preMergeCount    = g_rfRenderState.lastPreMergeCount;
    out->vertexBytes      = g_rfRenderState.lastVertexBytes;
    rfC3DGetTextureFrameStats(&out->texTev, &out->texRequested, &out->texResolved,
                              &out->texFallback, &out->texGraySkipped, &out->texDirect,
                              &out->texInvalid, &out->texCacheMiss, nullptr);
    rfC3DGetTextureMemoryStats(&out->texLiveCount, &out->texLiveBytes, &out->texRetiredCount,
                               &out->texRetiredBytes, &out->texCreateFailCount,
                               &out->texCreateFailBytes, &out->linearFree, &out->vramFree);
    out->ovfDrawCommandArrayFull     = g_rfOverflowStats.drawCommandArrayFull;
    out->ovfVertexRingExhausted      = g_rfOverflowStats.vertexRingExhausted;
    out->ovfVertexRingGrowFail       = g_rfOverflowStats.vertexRingGrowFail;
    out->ovfUniformAllocFail         = g_rfOverflowStats.uniformAllocFail;
    out->ovfTexBindingsAllocFail     = g_rfOverflowStats.texBindingsAllocFail;
    out->ovfRenderCommandGrowFail    = g_rfOverflowStats.renderCommandGrowFail;
    out->ovfVertexUploadClamped      = g_rfOverflowStats.vertexUploadClamped;
    out->ovfEfbCopyArrayFull         = g_rfOverflowStats.efbCopyArrayFull;
    out->ovfTextureDecodeOrCreateFail = g_rfOverflowStats.textureDecodeOrCreateFail;
    out->ovfGpuTextureCreateFail     = g_rfOverflowStats.gpuTextureCreateFail;
    out->ovfGpuTransferMapFail       = g_rfOverflowStats.gpuTransferMapFail;
    out->ovfN3dsIndexPackFail        = g_rfOverflowStats.n3dsIndexPackFail;
}

extern "C" void rfC3DDiagGetProfileTotals(RFC3DProfileTotals* out) {
    if (!out) return;
    *out = s_profile;
    rfC3DTevGetCounters(&out->tevTranslations, &out->tevApplies);
    rfC3DTextureGetCreateTotals(&out->textureCreates, &out->textureCreateBytes);
}

static void rfC3DProcessFrame(RFGPUFrameData* frameData) {
    rfC3DResetTextureFrameStats();
    if (!frameData || !s_topTarget) return;
    const u64 processStart = s_diagEnabled ? svcGetSystemTick() : 0;
    u64 phaseStart = processStart;
    u64 efbTicks   = 0;

    s_pendingVSync.exchange(-1, std::memory_order_acquire);
    s_pendingRenderScale.exchange(-1.0f, std::memory_order_acquire);

    s_lastPreMergeCount = frameData->commandCount;
    s_lastVertexBytes   = frameData->cpuWriteOffset;
    rainfall::frame::finalizeCommands(frameData);
    const u32 mergedCount = rainfall::frame::mergeCommands(frameData);
    s_lastDrawCount = frameData->commandCount - mergedCount;
    g_rfRenderState.lastDrawCount     = s_lastDrawCount;
    g_rfRenderState.lastPreMergeCount = s_lastPreMergeCount;
    g_rfRenderState.lastVertexBytes   = s_lastVertexBytes;

    if (frameData->cpuWriteOffset > 0) {
        GSPGPU_FlushDataCache(frameData->cpuBuffer, frameData->cpuWriteOffset);
    }

    const u32 clearColor = rfC3DPackClearColor(frameData->clearColor);

    u8 beginFlags = 0;
    if (s_diagPresentMode == RF_C3D_PRESENT_NONBLOCK) {
        beginFlags = C3D_FRAME_NONBLOCK;
    } else if (s_diagPresentMode == RF_C3D_PRESENT_VSYNC) {
        beginFlags = C3D_FRAME_SYNCDRAW;
    }
    rfC3DEFBFreeRetired();
    const u64 beginStart = s_diagEnabled ? svcGetSystemTick() : 0;
    const bool began = C3D_FrameBegin(beginFlags);
    if (s_diagEnabled) {
        phaseStart           = svcGetSystemTick();
        s_diagBeginWaitTicks = phaseStart - beginStart;
        s_diagGpuMs          = C3D_GetDrawingTime();
        s_diagCpuMs          = C3D_GetProcessingTime();
        s_profile.prepareTicks   += beginStart - processStart;
        s_profile.beginWaitTicks += s_diagBeginWaitTicks;
    }
    if (!began) {
        s_diagPresentSkipped++;
        s_profile.presentSkipped++;
        return;
    }
    if (s_ringOrphan) {
        linearFree(s_ringOrphan);
        s_ringOrphan = nullptr;
    }
    if (frameData->cpuWriteOffset > s_diagRingHighWater) {
        s_diagRingHighWater = frameData->cpuWriteOffset;
    }
    rfC3DTextureFreeRetired();
    rfC3DTextureBeginFrame();
    const bool indicesReady = rfC3DPrepareIndices(frameData);
    rfC3DApplyPersistentVertexResetIfPending();
    C3D_RenderTargetClear(s_topTarget, C3D_CLEAR_ALL, clearColor, 0);
    C3D_FrameDrawOn(s_topTarget);
    rfC3DInvalidateCachedDrawState();
    rfC3DResolveMemoBeginFrame();

    rfC3DEFBBeginFrame(frameData);
    rfC3DSetRouteTargets(s_topTarget, s_offscreenTarget);
    rfC3DBeginOffscreenFrame();
    if (s_diagEnabled) {
        const u64 now = svcGetSystemTick();
        s_profile.prepareTicks += now - phaseStart;
        phaseStart = now;
    }
    rfC3DBeginKickFrame();

    if (frameData->efbCopyCount > 0) {
        u32 cmdStart = 0;
        u32 efbIdx   = 0;
        while (cmdStart < frameData->commandCount || efbIdx < frameData->efbCopyCount) {
            u32 cmdEnd = frameData->commandCount;
            u32 curEfb = 0xFFFFFFFFu;
            for (u32 e = efbIdx; e < frameData->efbCopyCount; e++) {
                if (frameData->efbCopies[e].afterCommandIndex >= cmdStart &&
                    frameData->efbCopies[e].afterCommandIndex < cmdEnd) {
                    cmdEnd = frameData->efbCopies[e].afterCommandIndex;
                    curEfb = e;
                }
            }

            if (cmdStart < cmdEnd) {
                rfC3DFlushDrawCommandRangeInternal(frameData, cmdStart, cmdEnd,
                                                    indicesReady);
            }

            if (curEfb != 0xFFFFFFFFu) {
                rfC3DEFBReserveQueue();
                const RFGPUEFBCopyCmd& efb = frameData->efbCopies[curEfb];
                const bool srcOffscreen = s_offscreenTarget &&
                                          rfC3DLastFlushEndedOffscreen();
                C3D_RenderTarget* srcTarget = srcOffscreen ? s_offscreenTarget : s_topTarget;
                const u64 efbStart = s_diagEnabled ? svcGetSystemTick() : 0;
                if (!efb.isDepth && efb.destPtr) {
                    rfC3DEFBCaptureColorRT(&efb, srcTarget);
                } else if (efb.isDepth && efb.destPtr && s_topTarget->frameBuf.depthBuf) {
                    rfC3DEFBCaptureDepth(&efb, s_topTarget->frameBuf.depthBuf,
                                         s_topTarget->frameBuf.width, s_topTarget->frameBuf.height);
                }
                if (efb.clear) {
                    const bool fullRect =
                        (efb.srcW == 0 || efb.srcH == 0) ||
                        ((float)efb.srcW >= RF_C3D_EFB_SRC_W - 8.0f &&
                         (float)efb.srcH >= RF_C3D_EFB_SRC_H - 8.0f);
                    if (fullRect) {
                        const u32 ec = ((u32)efb.clearR << 24) | ((u32)efb.clearG << 16) |
                                       ((u32)efb.clearB << 8) | (u32)efb.clearA;
                        C3D_RenderTargetClear(srcTarget, C3D_CLEAR_ALL, ec, 0);
                        rfC3DEFBInvalidateScratch();
                    }
                }
                if (efbStart != 0) efbTicks += svcGetSystemTick() - efbStart;
                C3D_FrameDrawOn(s_topTarget);
                rfC3DInvalidateCachedDrawState();
                efbIdx   = curEfb + 1;
                cmdStart = cmdEnd;
            } else {
                cmdStart = cmdEnd;
                break;
            }
        }

        if (cmdStart < frameData->commandCount) {
            rfC3DFlushDrawCommandRangeInternal(frameData, cmdStart,
                                                frameData->commandCount, indicesReady);
        }
    } else if (frameData->commandCount > 0) {
        rfC3DFlushDrawCommandRangeInternal(frameData, 0, frameData->commandCount,
                                            indicesReady);
    }

    if (s_offscreenTarget) {
        C3D_FrameDrawOn(s_topTarget);
    }

    if (s_diagTextureEvict) rfC3DTextureEvictOverBudget();
    if (s_diagPageReclaim) rfC3DReclaimDeadPersistentPages();

    g_rfC3DSubmitCommands = frameData->commandCount;
    g_rfC3DSubmitBytes    = frameData->cpuWriteOffset;
    g_rfC3DSubmitsIssued++;
    const u64 endStart = s_diagEnabled ? svcGetSystemTick() : 0;
    C3D_FrameEnd(GX_CMDLIST_FLUSH);
    if (s_diagEnabled) {
        const u64 now = svcGetSystemTick();
        s_diagFrameEndTicks = now - endStart;
        s_profile.emitTicks     += endStart - phaseStart - efbTicks;
        s_profile.efbTicks      += efbTicks;
        s_profile.frameEndTicks += s_diagFrameEndTicks;
        s_profile.commandBytes  += (u64)(C3D_GetCmdBufUsage() * (float)RF_C3D_CMDBUF_BYTES);
        phaseStart = now;
    }
    g_rfC3DSubmitsDone++;

    rfC3DUpdateVertexRing(frameData);

    rfC3DEFBReclaimStale();

    rfTextureCacheFlushDeferred();

    if (s_diagEnabled) {
        RFC3DEFBFrameStats efbStats;
        rfC3DEFBGetFrameStats(&efbStats);
        s_profile.frames++;
        s_profile.finishTicks    += svcGetSystemTick() - phaseStart;
        s_profile.gpuMicros      += (u64)(s_diagGpuMs * 1000.0f);
        s_profile.drawCount      += s_lastDrawCount;
        s_profile.preMergeCount  += s_lastPreMergeCount;
        s_profile.vertexBytes    += s_lastVertexBytes;
        s_profile.efbCopies      += efbStats.copies;
        s_profile.efbGpuDrains   += efbStats.gpuDrains;
        s_profile.efbCpuCaptures += efbStats.cpuCaptures;
    }

    g_rfRenderThreadFramesDone.fetch_add(1, std::memory_order_release);
}

bool RFBackendC3D::init(const RFBackendInitParams* params) {
    if (s_initialized) return true;
    if (!params) return false;
    s_initParams    = *params;
    s_getClearColor = params->getClearColor;

    gfxInitDefault();

    if (!C3D_Init(RF_C3D_CMDBUF_BYTES)) {
        fprintf(stderr, "[rfc3d] C3D_Init failed\n");
        gfxExit();
        return false;
    }

    s_topTarget = C3D_RenderTargetCreate(RF_C3D_SCREEN_H, RF_C3D_SCREEN_W,
                                         GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    if (!s_topTarget) {
        fprintf(stderr, "[rfc3d] C3D_RenderTargetCreate failed\n");
        C3D_Fini();
        gfxExit();
        return false;
    }
    C3D_RenderTargetSetOutput(s_topTarget, GFX_TOP, GFX_LEFT,
                              RF_C3D_DISPLAY_TRANSFER_FLAGS);

    s_offscreenTarget = C3D_RenderTargetCreate(RF_C3D_SCREEN_H, RF_C3D_SCREEN_W,
                                               GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);

    rainfall::frame::init(&s_frame, RF_C3D_RING_BUFFER_SIZE,
                          RF_C3D_UNIFORM_BUFFER_SIZE, RF_C3D_MAX_DRAW_COMMANDS);
    if (!s_frame.cpuBuffer) {
        fprintf(stderr, "[rfc3d] rfGPUFrameInit failed\n");
        shutdown();
        return false;
    }

    if (!rfC3DShaderProgramsInit()) {
        fprintf(stderr, "[rfc3d] shader program init failed\n");
        shutdown();
        return false;
    }
    if (!rfC3DTexturesInit()) {
        fprintf(stderr, "[rfc3d] texture init failed\n");
        shutdown();
        return false;
    }
    rfC3DEFBInit();

    rfWindowInitSubsystem();
    s_window.create(params->windowTitle ? params->windowTitle : "Rainfall",
                    RF_C3D_SCREEN_W, RF_C3D_SCREEN_H, 0);
    rfSetActiveWindow(&s_window);

    s_cpuDepthBuffer = (float*)calloc(64, sizeof(float));
    if (!s_cpuDepthBuffer) {
        shutdown();
        return false;
    }
    for (u32 i = 0; i < 64; i++) {
        s_cpuDepthBuffer[i] = 1.0f;
        g_rfRenderState.peekZSparseDepth[i] = 1.0f;
    }

    g_rfRenderState.gameWidth         = params->gameWidth  > 0 ? params->gameWidth  : 640;
    g_rfRenderState.gameHeight        = params->gameHeight > 0 ? params->gameHeight : 480;
    g_rfRenderState.renderWidth       = RF_C3D_SCREEN_W;
    g_rfRenderState.renderHeight      = RF_C3D_SCREEN_H;
    g_rfRenderState.windowWidth       = RF_C3D_SCREEN_W;
    g_rfRenderState.windowHeight      = RF_C3D_SCREEN_H;
    g_rfRenderState.viewportX         = 0;
    g_rfRenderState.viewportY         = 0;
    g_rfRenderState.viewportWidth     = RF_C3D_SCREEN_W;
    g_rfRenderState.viewportHeight    = RF_C3D_SCREEN_H;
    g_rfRenderState.gameAspectRatio   =
        (float)g_rfRenderState.gameWidth / (float)g_rfRenderState.gameHeight;
    g_rfRenderState.depthIsSampleable = false;
    g_rfRenderState.hasStencil        = true;
    g_rfRenderState.cpuDepthBuffer    = s_cpuDepthBuffer;
    g_rfRenderState.peekZWidth        = RF_C3D_SCREEN_W;
    g_rfRenderState.peekZHeight       = RF_C3D_SCREEN_H;

    rainfall::frame::reset(&s_frame);
    rfC3DSnapshotFrameClearColor(&s_frame);
    g_rfRenderState.frameData = &s_frame;
    rfSetGPUFrameData(&s_frame);

    s_initialized = true;
    return true;
}

void RFBackendC3D::shutdown() {
    rfC3DDestroyPersistentVertexPages();
    rfC3DEFBShutdown();
    rfC3DTexturesShutdown();
    rfC3DFogRampShutdown();
    rfC3DShaderProgramsShutdown();

    rfC3DRestoreVertexRing(&s_frame);
    if (s_frame.cpuBuffer) {
        rainfall::frame::shutdown(&s_frame);
    }
    rfC3DShutdownIndices();

    if (s_cpuDepthBuffer) {
        free(s_cpuDepthBuffer);
        s_cpuDepthBuffer = nullptr;
    }

    if (s_offscreenTarget) {
        C3D_RenderTargetDelete(s_offscreenTarget);
        s_offscreenTarget = nullptr;
    }

    if (s_topTarget) {
        C3D_RenderTargetDelete(s_topTarget);
        s_topTarget = nullptr;
        C3D_Fini();
        gfxExit();
    }

    s_window.destroy();
    rfSetActiveWindow(nullptr);

    g_rfRenderState.frameData      = nullptr;
    g_rfRenderState.cpuDepthBuffer = nullptr;
    rfSetGPUFrameData(nullptr);

    s_initialized = false;
}

bool RFBackendC3D::beginFrame() {
    return s_initialized;
}

void RFBackendC3D::endFrame() {
    if (!s_initialized) return;

    rfC3DSnapshotFrameClearColor(&s_frame);
    rfC3DProcessFrame(&s_frame);

    rainfall::frame::reset(&s_frame);
    rfC3DSnapshotFrameClearColor(&s_frame);
    g_rfRenderState.frameData = &s_frame;
    rfSetGPUFrameData(&s_frame);
}

bool RFBackendC3D::frameIsDiscardable(const RFGPUFrameData* frame) const {
    switch (s_diagFrameSkipMode) {
        case RF_C3D_FRAMESKIP_SAFE: return frame == nullptr || frame->efbCopyCount == 0;
        case RF_C3D_FRAMESKIP_ON:   return rfC3DEFBFrameIsDiscardable(frame) != 0;
        default:                    return false;
    }
}

void RFBackendC3D::discardFrame() {
    if (!s_initialized) return;

    rainfall::frame::reset(&s_frame);
    rfC3DSnapshotFrameClearColor(&s_frame);
    g_rfRenderState.frameData = &s_frame;
    rfSetGPUFrameData(&s_frame);
}

bool RFBackendC3D::processEvents() {
    if (!s_initialized) return false;
    return aptMainLoop();
}

void RFBackendC3D::setWindowViewport(int x, int y, int w, int h) {
    (void)x;
    (void)y;
    (void)w;
    (void)h;
}

void RFBackendC3D::setGameAspectRatio(float aspect) {
    if (aspect > 0.1f) {
        g_rfRenderState.gameAspectRatio = aspect;
    }
}

bool RFBackendC3D::depthIsSampleable() {
    return g_rfRenderState.depthIsSampleable;
}
bool RFBackendC3D::hasStencil() {
    return g_rfRenderState.hasStencil;
}
float* RFBackendC3D::getCPUDepthBuffer() {
    return g_rfRenderState.cpuDepthBuffer;
}
u32 RFBackendC3D::getDepthBufferWidth() {
    return g_rfRenderState.peekZWidth;
}
u32 RFBackendC3D::getDepthBufferHeight() {
    return g_rfRenderState.peekZHeight;
}
void RFBackendC3D::getStats(u32* drawCount, u32* preMergeCount, u32* vertexBytes) {
    if (drawCount)     *drawCount     = g_rfRenderState.lastDrawCount;
    if (preMergeCount) *preMergeCount = g_rfRenderState.lastPreMergeCount;
    if (vertexBytes)   *vertexBytes   = g_rfRenderState.lastVertexBytes;
}

RFGPUHandle RFBackendC3D::getNativeDevice() {
    return RF_GPU_HANDLE_NULL;
}

void RFBackendC3D::setCustomHLSLSource(const char* source) {
    (void)source;
}
void RFBackendC3D::precompileCustomHLSL(const char* source) {
    (void)source;
}
void RFBackendC3D::setCustomHLSLSources(const char* vsSource, const char* fsSource) {
    (void)vsSource;
    (void)fsSource;
}
void RFBackendC3D::precompileCustomHLSLSources(const char* vsSource, const char* fsSource) {
    (void)vsSource;
    (void)fsSource;
}

extern "C" void* rfRendererGetDevice(void)          { return nullptr; }
extern "C" void* rfRendererGetCommandBuffer(void)   { return nullptr; }
extern "C" void* rfRendererGetOffscreenColor(void)  { return nullptr; }
extern "C" void* rfRendererGetDepthTexture(void)    { return nullptr; }
extern "C" void* rfRendererGetVertexBuffer(void)    { return nullptr; }
extern "C" int   rfRendererGetDepthFormat(void)     { return 0; }
extern "C" int   rfRendererGetColorFormat(void)     { return 0; }

#endif
