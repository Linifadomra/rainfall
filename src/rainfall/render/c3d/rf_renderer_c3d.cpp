#ifdef __3DS__

#include "rainfall/render/backend.h"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/texture/texture_cache.h"
#include "rainfall/window.h"
#include "backend_c3d_internal.h"
#include "backend_c3d.h"

#define RF_CTRU_COMPAT_CITRO3D
#include <rainfall/platform/ctru_compat.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <atomic>

static void rf3dTrace1(const char* buf) {
    write(2, buf, strlen(buf));
}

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

#ifndef RF_C3D_TEX_EVICT_FLOOR
#define RF_C3D_TEX_EVICT_FLOOR (1536u * 1024u)
#endif
#ifndef RF_C3D_TEX_EVICT_CEIL
#define RF_C3D_TEX_EVICT_CEIL (2560u * 1024u)
#endif

static void rfC3DProcessFrame(RFGPUFrameData* frameData) {
    rfC3DResetTextureFrameStats();
    if (!frameData || !s_topTarget) return;

    s_pendingVSync.exchange(-1, std::memory_order_acquire);
    s_pendingRenderScale.exchange(-1.0f, std::memory_order_acquire);

    s_lastPreMergeCount = frameData->commandCount;
    s_lastVertexBytes   = frameData->cpuWriteOffset;
    rainfall::frame::finalizeCommands(frameData);
    rainfall::frame::mergeCommands(frameData);
    s_lastDrawCount = frameData->commandCount;
    g_rfRenderState.lastDrawCount     = s_lastDrawCount;
    g_rfRenderState.lastPreMergeCount = s_lastPreMergeCount;
    g_rfRenderState.lastVertexBytes   = s_lastVertexBytes;

    if (frameData->cpuWriteOffset > 0) {
        GSPGPU_FlushDataCache(frameData->cpuBuffer, frameData->cpuWriteOffset);
    }

    const u32 clearColor = rfC3DPackClearColor(frameData->clearColor);

    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    const bool indicesReady = rfC3DPrepareIndices(frameData);
    rfC3DApplyPersistentVertexResetIfPending();
    C3D_RenderTargetClear(s_topTarget, C3D_CLEAR_ALL, clearColor, 0);
    C3D_FrameDrawOn(s_topTarget);
    rfC3DInvalidateCachedDrawState();
    rfC3DResolveMemoBeginFrame();

    rfC3DEFBBeginFrame(frameData);
    rfC3DSetRouteTargets(s_topTarget, s_offscreenTarget);
    rfC3DBeginOffscreenFrame();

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
                const RFGPUEFBCopyCmd& efb = frameData->efbCopies[curEfb];
                const bool srcOffscreen = s_offscreenTarget &&
                                          rfC3DLastFlushEndedOffscreen();
                C3D_RenderTarget* srcTarget = srcOffscreen ? s_offscreenTarget : s_topTarget;
                if (!efb.isDepth && efb.destPtr) {
                    rfC3DEFBCaptureColorRT(&efb, srcTarget);
                } else if (efb.isDepth && efb.destPtr && s_topTarget->frameBuf.depthBuf) {
                    rfC3DEFBCaptureDepth(&efb, s_topTarget->frameBuf.depthBuf,
                                         s_topTarget->frameBuf.width, s_topTarget->frameBuf.height);
                }
                if (efb.clear) {
                    const u32 ec = ((u32)efb.clearR << 24) | ((u32)efb.clearG << 16) |
                                   ((u32)efb.clearB << 8) | (u32)efb.clearA;
                    C3D_RenderTargetClear(srcTarget, C3D_CLEAR_ALL, ec, 0);
                }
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

    {
        static unsigned s_n = 0;
        if ((s_n++ % 30u) == 0u) {
            u32 tev = 0, req = 0, res = 0, fb = 0, gray = 0;
            u32 direct = 0, invalid = 0, cacheMiss = 0, cacheMissFormat[16] = {};
            rfC3DGetTextureFrameStats(&tev, &req, &res, &fb, &gray, &direct, &invalid,
                                      &cacheMiss, cacheMissFormat);
            u32 dt = 0, dcfg = 0, dtn = 0, dbig = 0;
            rfC3DGetDrawDbgStats(&dt, &dcfg, &dtn, &dbig);
            u32 sSeen = 0, sV0 = 0, sNI = 0, sCull = 0, sNT = 0;
            rfC3DGetDrawSkipStats(&sSeen, &sV0, &sNI, &sCull, &sNT);
            float bvp[4] = {0}, bsc[4] = {0}, bv0[3] = {0}, bClip[3] = {0}, bPzw[8] = {0};
            u32 bmap[4] = {0}, bOrtho = 0, bDepth = 0;
            rfC3DGetBigDrawInfo(bvp, bsc, bmap, &bOrtho, bv0, bClip, &bDepth);
            rfC3DGetBigDrawProjZW(bPzw);
            u32 bLmask = 0, bVcol = 0, bVOff = 0, bReached = 0, bIphys = 0, bVphys = 0;
            float bArea = 0;
            rfC3DGetBigDrawLight(&bLmask, &bVcol);
            rfC3DGetBigDrawVtx(&bVOff, &bArea, &bReached, &bIphys, &bVphys);
            char b[1024];
            snprintf(b, sizeof(b),
                "[rf3d] pre=%u post=%u seen=%u drawn=%u efb=%u | cfg=%u big=%u flip=%u | tev=%u res=%u fb=%u miss=%u | map=%u,%u,%u,%u depth=0x%x ndcYZ=%.3f,%.3f | vOff=%u m60=%u bigReached=%u idxPhys=0x%x vtxPhys=0x%x d=%d area=%.2f p0=%.1f,%.1f,%.1f p1=%.1f,%.1f,%.1f p2=%.1f,%.1f\n",
                (unsigned)s_lastPreMergeCount, (unsigned)s_lastDrawCount,
                (unsigned)sSeen, (unsigned)dt, (unsigned)frameData->efbCopyCount,
                (unsigned)dcfg, (unsigned)dbig, (unsigned)dtn,
                (unsigned)tev, (unsigned)res, (unsigned)fb, (unsigned)cacheMiss,
                (unsigned)bmap[0], (unsigned)bmap[1], (unsigned)bmap[2], (unsigned)bmap[3],
                (unsigned)bDepth,
                bClip[2] != 0.0f ? bClip[0]/bClip[2] : 0.0f,
                bClip[2] != 0.0f ? bClip[1]/bClip[2] : 0.0f,
                (unsigned)bVOff, (unsigned)(bVOff % 60u),
                (unsigned)bReached, (unsigned)bIphys, (unsigned)bVphys, (int)((long)bIphys-(long)bVphys), bArea,
                bPzw[0], bPzw[1], bPzw[2], bPzw[3], bPzw[4], bPzw[5], bPzw[6], bPzw[7]);
            rf3dTrace1(b);
        }
    }

    g_rfC3DSubmitCommands = frameData->commandCount;
    g_rfC3DSubmitBytes    = frameData->cpuWriteOffset;
    g_rfC3DSubmitsIssued++;
    C3D_FrameEnd(0);
    g_rfC3DSubmitsDone++;

    rfC3DEFBReclaimStale();

    rfTextureCacheFlushDeferred();

    g_rfRenderThreadFramesDone.fetch_add(1, std::memory_order_release);
}

bool RFBackendC3D::init(const RFBackendInitParams* params) {
    if (s_initialized) return true;
    if (!params) return false;
    s_initParams    = *params;
    s_getClearColor = params->getClearColor;

    gfxInitDefault();

    if (!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 8)) {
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
    rfC3DShaderProgramsShutdown();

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
