#include "rainfall/render/backend.h"
#include "dolphin/gx.h"
#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/gpu/viewport_math.h"
#include "rainfall/render/common/efb_copy_policy.h"
#include "rainfall/render/common/efb_frame_split.h"
#include "rainfall/render/common/shader_gen_common.h"
#include "rainfall/render/texture/texture_cache.h"
#include "rainfall/window.h"

#include "backend_deko3d.h"
#include "backend_deko3d_internal.h"
#include "deko3d_context.h"

#include <switch.h>
#include <deko3d.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <atomic>

using namespace rainfall::frame;

namespace {

constexpr u32 kFramebufferCount = 2;

static DkMemBlock g_framebufferMemBlock;
static DkImage g_framebuffers[kFramebufferCount];
static DkSwapchain g_swapchain;

static u32 g_fbWidth = 1280;
static u32 g_fbHeight = 720;
static bool g_graphicsReady = false;

static bool s_initialized = false;
static bool s_pipelinesReady = false;
static rainfall::backend::InitParams s_initParams = {};
static void (*s_onEvent)(void*) = nullptr;
static void (*s_getClearColor)(float*, float*, float*, float*) = nullptr;
static void (*s_onDeko3dPresentOverlay)(void*, int, int) = nullptr;

static rainfall::Window s_window;
static rainfall::gpu::FrameData s_frameData = {};

static int s_renderWidth = 640;
static int s_renderHeight = 480;
static int s_windowWidth = 640;
static int s_windowHeight = 480;
static int s_gameW = 640;
static int s_gameH = 480;

static std::atomic<float> s_gameAspectRatio = 4.0f / 3.0f;

static int s_viewportX = 0;
static int s_viewportY = 0;
static int s_viewportWidth = 640;
static int s_viewportHeight = 480;

static int s_flushVpX = 0;
static int s_flushVpY = 0;
static int s_flushVpW = 640;
static int s_flushVpH = 480;

static DkMemBlock s_offscreenColorMem = nullptr;
static DkImage s_offscreenColorImage = {};
static DkImageLayout s_offscreenColorLayout = {};

static DkMemBlock s_offscreenDepthMem = nullptr;
static DkImage s_offscreenDepthImage = {};
static DkImageLayout s_offscreenDepthLayout = {};

static float* s_cpuDepthBuffer = nullptr;
static u32 s_peekZWidth = 0;
static u32 s_peekZHeight = 0;

static constexpr int kPeekZDlSlots = 2;
static DkMemBlock s_depthReadbackMem[kPeekZDlSlots] = {};
static u32 s_depthReadbackCapacity[kPeekZDlSlots] = {};
static u32 s_depthDownloadCount[kPeekZDlSlots] = {};
static s16 s_depthDownloadPx[kPeekZDlSlots][rainfall::gpu::kPeekzMax] = {};
static s16 s_depthDownloadPy[kPeekZDlSlots][rainfall::gpu::kPeekzMax] = {};
static int s_peekZWrite = 0;
static int s_peekZRead = 0;
static int s_peekZInFlight = 0;

static int peekZAcquireDlSlot() {
    if (s_peekZInFlight >= kPeekZDlSlots || !s_depthReadbackMem[s_peekZWrite]) return -1;
    return s_peekZWrite;
}

static void peekZCommitDlSlot() {
    s_peekZWrite = (s_peekZWrite + 1) % kPeekZDlSlots;
    s_peekZInFlight++;
}

static void peekZPopDlSlot() {
    s_peekZRead = (s_peekZRead + 1) % kPeekZDlSlots;
    s_peekZInFlight--;
}

static void peekZResetDlRing() {
    s_peekZWrite = 0;
    s_peekZRead = 0;
    s_peekZInFlight = 0;
}

static DkFence s_frameFence = {};
static bool s_frameFenceValid = false;
static bool s_frameResourcesNeedReset = false;

static DkShader s_depthToIA8VS = {};
static DkShader s_depthToIA8FS = {};
static DkRasterizerState s_depthToIA8Rasterizer = {};
static DkColorState s_depthToIA8ColorState = {};
static DkColorWriteState s_depthToIA8ColorWrite = {};
static DkBlendState s_depthToIA8Blend = {};
static DkDepthStencilState s_depthToIA8DepthStencil = {};
static DkMemBlock s_depthCopyUniformMem = nullptr;
static u32 s_offscreenDepthTexIndex = 0;
static u32 s_depthCopySamplerIndex = 0;

static u32 s_lastDrawCount = 0;
static u32 s_lastPreMergeCount = 0;
static u32 s_lastVertexBytes = 0;

static u32 s_diagFrameNumber = 0;
static u32 s_diagLastEfbSignature = 0;
static bool s_diagTraceEfbThisFrame = false;

static u32 deko3dDiagMix(u32 hash, uintptr_t value) {
    hash ^= static_cast<u32>(value);
    hash *= 16777619u;
    hash ^= static_cast<u32>(value >> 32);
    return hash * 16777619u;
}

static void deko3dDiagBeginFrame(const rainfall::gpu::FrameData* frameData) {
    s_diagFrameNumber++;
    s_diagTraceEfbThisFrame = false;
    if (!frameData) {
        return;
    }

    u32 signature = 2166136261u;
    signature = deko3dDiagMix(signature, frameData->efbCopyCount);
    for (u32 i = 0; i < frameData->efbCopyCount; i++) {
        const rainfall::gpu::EFBCopyCmd& copy = frameData->efbCopies[i];
        signature = deko3dDiagMix(signature, reinterpret_cast<uintptr_t>(copy.destPtr));
        signature = deko3dDiagMix(signature, copy.afterCommandIndex);
        signature = deko3dDiagMix(signature,
                                  static_cast<u32>(copy.srcX) |
                                      (static_cast<u32>(copy.srcY) << 16));
        signature = deko3dDiagMix(signature,
                                  static_cast<u32>(copy.srcW) |
                                      (static_cast<u32>(copy.srcH) << 16));
        signature = deko3dDiagMix(signature,
                                  static_cast<u32>(copy.dstW) |
                                      (static_cast<u32>(copy.dstH) << 16));
        signature = deko3dDiagMix(signature,
                                  static_cast<u32>(copy.isDepth) |
                                      (static_cast<u32>(copy.isCtf) << 8) |
                                      (static_cast<u32>(copy.clear) << 16));
    }

    s_diagTraceEfbThisFrame =
        s_diagFrameNumber <= 8 || signature != s_diagLastEfbSignature ||
        (frameData->efbCopyCount != 0 && (s_diagFrameNumber % 120u) == 0);
    s_diagLastEfbSignature = signature;
    if (!s_diagTraceEfbThisFrame) {
        return;
    }
}

static inline u32 alignUpU32(u32 value, u32 alignment) {
    return (value + alignment - 1u) & ~(alignment - 1u);
}

static void waitFrameFence() {
    if (!s_frameFenceValid) {
        return;
    }
    dkFenceWait(&s_frameFence, -1);
    s_frameFenceValid = false;
}

static void recycleFrameResources() {
    waitFrameFence();
    rainfall::deko3d::textureFlushDeferredDestroy();
    if (s_frameResourcesNeedReset) {
        deko3dResetCmdBuf();
        rainfall::deko3d::textureStagingReset();
        s_frameResourcesNeedReset = false;
    }
}

static void signalFrameFence(DkCmdBuf cmdbuf) {
    waitFrameFence();
    memset(&s_frameFence, 0, sizeof(s_frameFence));
    dkCmdBufSignalFence(cmdbuf, &s_frameFence, true);
    s_frameFenceValid = true;
}

static void recalculateViewport(int windowWidth, int windowHeight) {
    if (windowWidth <= 0 || windowHeight <= 0) {
        return;
    }
    const float gameAspect = s_gameAspectRatio.load(std::memory_order_relaxed);
    rainfall::LetterboxViewport vp = rainfall::viewport::computeLetterboxViewport(windowWidth, windowHeight, gameAspect);

    s_viewportX = vp.x;
    s_viewportY = vp.y;
    s_viewportWidth = vp.width;
    s_viewportHeight = vp.height;

    g_rfRenderState.viewportX = s_viewportX;
    g_rfRenderState.viewportY = s_viewportY;
    g_rfRenderState.viewportWidth = s_viewportWidth;
    g_rfRenderState.viewportHeight = s_viewportHeight;
    g_rfRenderState.windowWidth = windowWidth;
    g_rfRenderState.windowHeight = windowHeight;
}

static void refreshWindowViewportFromWindow() {
    if (!s_window) {
        return;
    }

    int newW = 0;
    int newH = 0;
    s_window.getSizeInPixels(&newW, &newH);
    if (newW <= 0 || newH <= 0) {
        s_window.getSize(&newW, &newH);
    }
    if (newW <= 0 || newH <= 0) {
        return;
    }

    s_windowWidth = newW;
    s_windowHeight = newH;
    g_fbWidth = static_cast<u32>(newW);
    g_fbHeight = static_cast<u32>(newH);
    recalculateViewport(newW, newH);
}

static void snapshotFrameClearColor(rainfall::gpu::FrameData* frameData) {
    if (!frameData) {
        return;
    }

    float clearR = 0.0f;
    float clearG = 0.0f;
    float clearB = 0.0f;
    float clearA = 1.0f;
    if (s_getClearColor) {
        s_getClearColor(&clearR, &clearG, &clearB, &clearA);
    }
    setClearColor(frameData, clearR, clearG, clearB, clearA);
}

static bool compileShaderStage(pipeline_stage stage, const char* glsl, DkShader* out) {
    return deko3dCompileShaderToDk(deko3dGetCodeMemBlock(), deko3dGetCodeMemOffsetPtr(), out,
                                   stage, glsl);
}

static bool createRenderTargetImage(DkDevice device, u32 width, u32 height, DkImageFormat format,
                                    u32 flags, DkMemBlock* outMem, DkImage* outImage,
                                    DkImageLayout* outLayout) {
    DkImageLayoutMaker maker;
    dkImageLayoutMakerDefaults(&maker, device);
    maker.format = format;
    maker.dimensions[0] = width;
    maker.dimensions[1] = height;
    maker.flags = flags;

    dkImageLayoutInitialize(outLayout, &maker);

    u32 size = static_cast<u32>(dkImageLayoutGetSize(outLayout));
    u32 align = dkImageLayoutGetAlignment(outLayout);
    size = deko3dAlignMemBlockSize(alignUpU32(size, align));

    *outMem = deko3dCreateMemBlock(size,
                                   DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached |
                                       DkMemBlockFlags_Image,
                                   "offscreen target");
    if (!*outMem) {
        return false;
    }

    dkImageInitialize(outImage, outLayout, *outMem, 0);
    return true;
}

static void destroyOffscreenTargets() {
    if (s_offscreenColorMem) {
        deko3dDestroyMemBlock(s_offscreenColorMem);
        s_offscreenColorMem = nullptr;
    }
    if (s_offscreenDepthMem) {
        deko3dDestroyMemBlock(s_offscreenDepthMem);
        s_offscreenDepthMem = nullptr;
    }
    s_offscreenColorImage = {};
    s_offscreenDepthImage = {};
    s_offscreenColorLayout = {};
    s_offscreenDepthLayout = {};
}

static void createOffscreenTargets() {
    destroyOffscreenTargets();

    DkDevice device = deko3dGetDevice();
    const u32 renderFlags = DkImageFlags_UsageRender | DkImageFlags_Usage2DEngine;

    if (!createRenderTargetImage(device, static_cast<u32>(s_renderWidth),
                                 static_cast<u32>(s_renderHeight),
                                 DkImageFormat_RGBA8_Unorm, renderFlags,
                                 &s_offscreenColorMem, &s_offscreenColorImage,
                                 &s_offscreenColorLayout)) {
        fprintf(stderr, "[deko3d] failed to create offscreen color target\n");
        return;
    }

    if (!createRenderTargetImage(device, static_cast<u32>(s_renderWidth),
                                 static_cast<u32>(s_renderHeight),
                                 DkImageFormat_ZF32, renderFlags,
                                 &s_offscreenDepthMem, &s_offscreenDepthImage,
                                 &s_offscreenDepthLayout)) {
        fprintf(stderr, "[deko3d] failed to create offscreen depth target\n");
        return;
    }
}

static void destroyDepthToIA8Pipeline() {
    s_depthToIA8VS = {};
    s_depthToIA8FS = {};
    if (s_depthCopyUniformMem) {
        deko3dDestroyMemBlock(s_depthCopyUniformMem);
        s_depthCopyUniformMem = nullptr;
    }
}

static void registerOffscreenDepthSampling() {
    s_offscreenDepthTexIndex =
        rainfall::deko3d::registerTransientImageDescriptor(&s_offscreenDepthImage, true);
    s_depthCopySamplerIndex = rainfall::deko3d::getDefaultSamplerIndex();
}

static void createDepthToIA8Pipeline() {
    destroyDepthToIA8Pipeline();

    rainfall::shader::DepthToIA8Target target;
    target.language = rainfall::shader::Lang::Glsl;
    target.explicitBindings = true;
    target.flipDepth = false;

    std::string vsSrc = std::string("#version 460\n") +
                        rainfall::shader::depthToIA8Vertex(target);
    std::string fsSrc = std::string("#version 460\n") +
                        rainfall::shader::depthToIA8Fragment(target);

    if (!compileShaderStage(pipeline_stage_vertex, vsSrc.c_str(), &s_depthToIA8VS) ||
        !compileShaderStage(pipeline_stage_fragment, fsSrc.c_str(), &s_depthToIA8FS)) {
        fprintf(stderr, "[deko3d] failed to compile depth-to-IA8 shaders\n");
        return;
    }

    dkRasterizerStateDefaults(&s_depthToIA8Rasterizer);
    dkColorStateDefaults(&s_depthToIA8ColorState);
    dkColorWriteStateDefaults(&s_depthToIA8ColorWrite);
    dkBlendStateDefaults(&s_depthToIA8Blend);
    dkDepthStencilStateDefaults(&s_depthToIA8DepthStencil);
    s_depthToIA8DepthStencil.depthTestEnable = false;
    s_depthToIA8DepthStencil.depthWriteEnable = false;

    s_depthCopyUniformMem = deko3dCreateMemBlock(
        256, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached, "depth copy uniform");
}

static void ensureDepthReadbackBuffer(int slot, u32 capacityBytes) {
    if (slot < 0 || slot >= kPeekZDlSlots) return;
    if (s_depthReadbackMem[slot] && s_depthReadbackCapacity[slot] >= capacityBytes) {
        return;
    }
    if (s_depthReadbackMem[slot]) {
        deko3dDestroyMemBlock(s_depthReadbackMem[slot]);
        s_depthReadbackMem[slot] = nullptr;
    }
    s_depthReadbackCapacity[slot] = deko3dAlignMemBlockSize(capacityBytes);
    s_depthReadbackMem[slot] = deko3dCreateMemBlock(
        s_depthReadbackCapacity[slot], DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached,
        "depth readback");
}

static void bindOffscreenRenderTargets(DkCmdBuf cmdbuf) {
    DkImageView colorView;
    DkImageView depthView;
    dkImageViewDefaults(&colorView, &s_offscreenColorImage);
    dkImageViewDefaults(&depthView, &s_offscreenDepthImage);
    DkImageView const* colorTargets[] = {&colorView};
    dkCmdBufBindRenderTargets(cmdbuf, colorTargets, 1, &depthView);
}

static void clearOffscreen(DkCmdBuf cmdbuf, float r, float g, float b, float a) {
    bindOffscreenRenderTargets(cmdbuf);
    DkViewport viewport = {0.0f, 0.0f, static_cast<float>(s_renderWidth),
                           static_cast<float>(s_renderHeight), 0.0f, 1.0f};
    DkScissor scissor = {0, 0, static_cast<u32>(s_renderWidth),
                         static_cast<u32>(s_renderHeight)};
    dkCmdBufSetViewports(cmdbuf, 0, &viewport, 1);
    dkCmdBufSetScissors(cmdbuf, 0, &scissor, 1);
    dkCmdBufClearColorFloat(cmdbuf, 0, DkColorMask_RGBA, r, g, b, a);
    dkCmdBufClearDepthStencil(cmdbuf, true, 1.0f, 0, 0);
}

static float gameBaseWidth() {
    return s_initParams.gameWidth > 0 ? static_cast<float>(s_initParams.gameWidth) : 640.0f;
}

static float gameBaseHeight() {
    return s_initParams.gameHeight > 0 ? static_cast<float>(s_initParams.gameHeight) : 480.0f;
}

static void clearOffscreenEFBRegion(DkCmdBuf cmdbuf, u16 srcX, u16 srcY, u16 srcW, u16 srcH,
                                    float r, float g, float b, float a) {
    const float scaleX = static_cast<float>(s_renderWidth) / gameBaseWidth();
    const float scaleY = static_cast<float>(s_renderHeight) / gameBaseHeight();

    int scX = static_cast<int>(srcX * scaleX);
    int scYTop = static_cast<int>(srcY * scaleY);
    int scW = static_cast<int>(srcW * scaleX);
    int scH = static_cast<int>(srcH * scaleY);
    if (scX < 0) {
        scW += scX;
        scX = 0;
    }
    if (scYTop < 0) {
        scH += scYTop;
        scYTop = 0;
    }
    if (scX + scW > s_renderWidth) {
        scW = s_renderWidth - scX;
    }
    if (scYTop + scH > s_renderHeight) {
        scH = s_renderHeight - scYTop;
    }
    if (scW <= 0 || scH <= 0) {
        return;
    }

    bindOffscreenRenderTargets(cmdbuf);
    DkViewport viewport = {0.0f, 0.0f, static_cast<float>(s_renderWidth),
                           static_cast<float>(s_renderHeight), 0.0f, 1.0f};
    DkScissor fullScissor = {0, 0, static_cast<u32>(s_renderWidth),
                             static_cast<u32>(s_renderHeight)};
    dkCmdBufSetViewports(cmdbuf, 0, &viewport, 1);
    dkCmdBufSetScissors(cmdbuf, 0, &fullScissor, 1);
    dkCmdBufClearDepthStencil(cmdbuf, true, 1.0f, 0, 0);

    DkScissor regionScissor = {static_cast<u32>(scX),
                               static_cast<u32>(s_renderHeight - (scYTop + scH)),
                               static_cast<u32>(scW), static_cast<u32>(scH)};
    dkCmdBufSetScissors(cmdbuf, 0, &regionScissor, 1);
    dkCmdBufClearColorFloat(cmdbuf, 0, DkColorMask_RGBA, r, g, b, a);
    dkCmdBufSetScissors(cmdbuf, 0, &fullScissor, 1);

    rainfall::deko3d::invalidateCachedDrawState();
}

static void uploadFrameVertices(const rainfall::gpu::FrameData* frame) {
    if (!frame) {
        return;
    }

    DkMemBlock vtxMem = deko3dGetVertexMemBlock();
    if (vtxMem && frame->cpuWriteOffset != 0) {
        u32 uploadSize = frame->cpuWriteOffset;
        const u32 vtxCapacity = static_cast<u32>(dkMemBlockGetSize(vtxMem));
        if (uploadSize > vtxCapacity) {
            uploadSize = vtxCapacity;
        }

        /* Frame fence was waited in recycleFrameResources() before recording. */
        memcpy(dkMemBlockGetCpuAddr(vtxMem), frame->cpuBuffer, uploadSize);
        dkMemBlockFlushCpuCache(vtxMem, 0, uploadSize);
    }

    DkMemBlock idxMem = deko3dGetIndexMemBlock();
    if (idxMem && frame->indexWriteOffset != 0 && frame->cpuIndexBuffer) {
        u32 uploadSize = frame->indexWriteOffset;
        const u32 idxCapacity = static_cast<u32>(dkMemBlockGetSize(idxMem));
        if (uploadSize > idxCapacity) {
            uploadSize = idxCapacity;
        }

        memcpy(dkMemBlockGetCpuAddr(idxMem), frame->cpuIndexBuffer, uploadSize);
        dkMemBlockFlushCpuCache(idxMem, 0, uploadSize);
    }
}

static void flushDrawRangeToOffscreen(rainfall::gpu::FrameData* frameData, u32 startCmd, u32 endCmd,
                                      bool clear, float clearR, float clearG, float clearB,
                                      float clearA) {
    DkCmdBuf cmdbuf = deko3dGetCmdBuf();
    bindOffscreenRenderTargets(cmdbuf);

    DkViewport viewport = {0.0f, 0.0f, static_cast<float>(s_renderWidth),
                           static_cast<float>(s_renderHeight), 0.0f, 1.0f};
    DkScissor scissor = {0, 0, static_cast<u32>(s_renderWidth),
                         static_cast<u32>(s_renderHeight)};
    dkCmdBufSetViewports(cmdbuf, 0, &viewport, 1);
    dkCmdBufSetScissors(cmdbuf, 0, &scissor, 1);

    if (clear) {
        dkCmdBufClearColorFloat(cmdbuf, 0, DkColorMask_RGBA, clearR, clearG, clearB, clearA);
        dkCmdBufClearDepthStencil(cmdbuf, true, 1.0f, 0, 0);
    }

    DkMemBlock vtxMem = deko3dGetVertexMemBlock();
    u32 vtxSize = vtxMem ? dkMemBlockGetSize(vtxMem) : 0;
    DkGpuAddr vtxAddr = vtxMem ? dkMemBlockGetGpuAddr(vtxMem) : DK_GPU_ADDR_INVALID;
    rainfall::deko3d::flushDrawCommandRangeInternal(vtxAddr, vtxSize, frameData, startCmd, endCmd,
                                        s_flushVpX, s_flushVpY, s_flushVpW, s_flushVpH);
}

static void primeFrameEFBTextures(const rainfall::gpu::FrameData* frameData) {
    if (!frameData) {
        return;
    }
    for (u32 i = 0; i < frameData->efbCopyCount; i++) {
        const rainfall::gpu::EFBCopyCmd& efb = frameData->efbCopies[i];
        if (!efb.destPtr) {
            continue;
        }
        rainfall::deko3d::efbGetOrCreate(efb.destPtr, efb.dstW, efb.dstH, efb.isDepth);
        rainfall::deko3d::efbNoteIsCtf(efb.destPtr, efb.isCtf);
    }
}

static void executeColorCopyBlit(const rainfall::gpu::EFBCopyCmd& efb, u32 destTexIndex) {
    DkImage destImage;
    if (!rainfall::deko3d::lookupTextureImage(destTexIndex, &destImage)) {
        return;
    }

    u16 destW = 0;
    u16 destH = 0;
    if (!rainfall::deko3d::lookupTextureExtents(destTexIndex, &destW, &destH, nullptr) ||
        destW == 0 || destH == 0) {
        destW = static_cast<u16>(s_renderWidth);
        destH = static_cast<u16>(s_renderHeight);
    }

    const int gameW = s_initParams.gameWidth > 0 ? s_initParams.gameWidth : 640;
    const int gameH = s_initParams.gameHeight > 0 ? s_initParams.gameHeight : 480;
    rainfall::efb::ScaledSrcRect src = {};
    rainfall::efb::copyScaleSrcRect(efb.srcX, efb.srcY, efb.srcW, efb.srcH, s_renderWidth, s_renderHeight,
                          gameW, gameH, &src);
    if (src.w <= 0 || src.h <= 0) {
        return;
    }

    DkImageView srcView;
    DkImageView dstView;
    dkImageViewDefaults(&srcView, &s_offscreenColorImage);
    dkImageViewDefaults(&dstView, &destImage);
    dstView.mipLevelOffset = 0;
    dstView.mipLevelCount = 1;

    DkImageRect srcRect = rainfall::deko3d::dkImageRect2D(static_cast<u32>(src.x), static_cast<u32>(src.yBottom),
                                          static_cast<u32>(src.w), static_cast<u32>(src.h));
    DkImageRect dstRect = rainfall::deko3d::dkImageRect2D(0, 0, destW, destH);

    DkCmdBuf cmdbuf = deko3dGetCmdBuf();
    u32 blitFlags = rainfall::efb::copyUseNearestFilter(efb.nearestFilter)
                        ? DkBlitFlag_FilterNearest
                        : DkBlitFlag_FilterLinear;
    blitFlags |= DkBlitFlag_FlipY;
    dkCmdBufBlitImage(cmdbuf, &srcView, &srcRect, &dstView, &dstRect, blitFlags, 0);

    rainfall::deko3d::invalidateCachedDrawState();
}

static void executeDepthCopyIA8(const rainfall::gpu::EFBCopyCmd& efb, u32 destTexIndex) {
    if (!dkShaderIsValid(&s_depthToIA8VS) || !dkShaderIsValid(&s_depthToIA8FS) ||
        !s_depthCopyUniformMem) {
        return;
    }

    DkImage destImage;
    if (!rainfall::deko3d::lookupTextureImage(destTexIndex, &destImage)) {
        return;
    }

    const int gameW = s_initParams.gameWidth > 0 ? s_initParams.gameWidth : 640;
    const int gameH = s_initParams.gameHeight > 0 ? s_initParams.gameHeight : 480;
    rainfall::efb::ScaledSrcRect src = {};
    rainfall::efb::copyScaleSrcRect(efb.srcX, efb.srcY, efb.srcW, efb.srcH, s_renderWidth, s_renderHeight,
                          gameW, gameH, &src);
    if (src.w <= 0 || src.h <= 0) {
        return;
    }

    const float nl = static_cast<float>(src.x) / static_cast<float>(s_renderWidth);
    const float nb = static_cast<float>(src.yBottom) / static_cast<float>(s_renderHeight);
    const float nw = static_cast<float>(src.w) / static_cast<float>(s_renderWidth);
    const float nh = static_cast<float>(src.h) / static_cast<float>(s_renderHeight);

    struct DepthCopyUniforms {
        float srcRect[4];
        float dstSize[2];
        float pad[2];
    } uniforms = {};
    uniforms.srcRect[0] = nl;
    uniforms.srcRect[1] = nb;
    uniforms.srcRect[2] = nw;
    uniforms.srcRect[3] = nh;
    uniforms.dstSize[0] = static_cast<float>(efb.dstW);
    uniforms.dstSize[1] = static_cast<float>(efb.dstH);
    memcpy(dkMemBlockGetCpuAddr(s_depthCopyUniformMem), &uniforms, sizeof(uniforms));
    dkMemBlockFlushCpuCache(s_depthCopyUniformMem, 0, sizeof(uniforms));

    DkCmdBuf cmdbuf = deko3dGetCmdBuf();

    DkImageView colorView;
    dkImageViewDefaults(&colorView, &destImage);
    DkImageView const* colorTargets[] = {&colorView};
    dkCmdBufBindRenderTargets(cmdbuf, colorTargets, 1, nullptr);

    DkViewport viewport = {0.0f, 0.0f, static_cast<float>(efb.dstW),
                           static_cast<float>(efb.dstH), 0.0f, 1.0f};
    DkScissor scissor = {0, 0, efb.dstW, efb.dstH};
    dkCmdBufSetViewports(cmdbuf, 0, &viewport, 1);
    dkCmdBufSetScissors(cmdbuf, 0, &scissor, 1);

    DkShader const* shaders[] = {&s_depthToIA8VS, &s_depthToIA8FS};
    dkCmdBufBindShaders(cmdbuf, DkStageFlag_GraphicsMask, shaders, 2);
    dkCmdBufBindRasterizerState(cmdbuf, &s_depthToIA8Rasterizer);
    dkCmdBufBindBlendStates(cmdbuf, 0, &s_depthToIA8Blend, 1);
    dkCmdBufBindColorState(cmdbuf, &s_depthToIA8ColorState);
    dkCmdBufBindColorWriteState(cmdbuf, &s_depthToIA8ColorWrite);
    dkCmdBufBindDepthStencilState(cmdbuf, &s_depthToIA8DepthStencil);

    dkCmdBufBindImageDescriptorSet(cmdbuf, deko3dGetImageDescriptorSetAddr(),
                                   deko3dGetImageDescriptorCount());
    dkCmdBufBindSamplerDescriptorSet(cmdbuf, deko3dGetSamplerDescriptorSetAddr(),
                                     deko3dGetSamplerDescriptorCount());

    const DkResHandle depthHandle =
        dkMakeTextureHandle(s_offscreenDepthTexIndex, s_depthCopySamplerIndex);
    dkCmdBufBindTextures(cmdbuf, DkStage_Fragment, 0, &depthHandle, 1);

    DkBufExtents uniformBuf = {};
    uniformBuf.addr = dkMemBlockGetGpuAddr(s_depthCopyUniformMem);
    uniformBuf.size = sizeof(uniforms);
    dkCmdBufBindUniformBuffers(cmdbuf, DkStage_Fragment, 1, &uniformBuf, 1);

    dkCmdBufDraw(cmdbuf, DkPrimitive_Triangles, 3, 1, 0, 0);
    rainfall::deko3d::invalidateCachedDrawState();
    rainfall::deko3d::invalidateRasterStateAfterPass();
}

static void recordDepthReadbackCopies(DkCmdBuf cmdbuf, const rainfall::gpu::FrameData* frameData,
                                      int slot) {
    if (!s_cpuDepthBuffer || !frameData || slot < 0 || slot >= kPeekZDlSlots) {
        return;
    }

    u32 sparseCount = frameData->peekZRequestCount;
    if (sparseCount == 0) {
        return;
    }
    if (sparseCount > rainfall::gpu::kPeekzMax) {
        sparseCount = rainfall::gpu::kPeekzMax;
    }

    const float scX = static_cast<float>(s_renderWidth) / gameBaseWidth();
    const float scY = static_cast<float>(s_renderHeight) / gameBaseHeight();
    ensureDepthReadbackBuffer(slot, sparseCount * sizeof(float));
    if (!s_depthReadbackMem[slot]) {
        return;
    }

    DkImageView srcView;
    dkImageViewDefaults(&srcView, &s_offscreenDepthImage);

    for (u32 i = 0; i < sparseCount; i++) {
        u32 px = static_cast<u32>(frameData->peekZRequestX[i] * scX);
        u32 pyTop = static_cast<u32>(frameData->peekZRequestY[i] * scY);
        if (px >= static_cast<u32>(s_renderWidth)) {
            px = static_cast<u32>(s_renderWidth) - 1;
        }
        if (pyTop >= static_cast<u32>(s_renderHeight)) {
            pyTop = static_cast<u32>(s_renderHeight) - 1;
        }

        const u32 py = static_cast<u32>(s_renderHeight) - 1u - pyTop;
        DkImageRect srcRect = rainfall::deko3d::dkImageRect2D(px, py, 1, 1);

        DkCopyBuf dst = {};
        dst.addr = dkMemBlockGetGpuAddr(s_depthReadbackMem[slot]) + i * sizeof(float);
        dst.rowLength = 1;
        dst.imageHeight = 1;

        dkCmdBufCopyImageToBuffer(cmdbuf, &srcView, &srcRect, &dst, 0);
        s_depthDownloadPx[slot][i] = frameData->peekZRequestX[i];
        s_depthDownloadPy[slot][i] = frameData->peekZRequestY[i];
    }

    s_depthDownloadCount[slot] = sparseCount;
    peekZCommitDlSlot();
}

static void resolvePendingDepthReadback() {
    if (!s_cpuDepthBuffer || s_peekZInFlight == 0) {
        return;
    }

    while (s_peekZInFlight > 0) {
        const int slot = s_peekZRead;
        if (!s_depthReadbackMem[slot]) {
            peekZPopDlSlot();
            continue;
        }

        u32 sparseCount = s_depthDownloadCount[slot];
        if (sparseCount > rainfall::gpu::kPeekzMax) {
            sparseCount = rainfall::gpu::kPeekzMax;
        }

        float* values = static_cast<float*>(dkMemBlockGetCpuAddr(s_depthReadbackMem[slot]));
        float depth[rainfall::gpu::kPeekzMax];
        for (u32 i = 0; i < sparseCount; i++) {
            depth[i] = values[i];
            s_cpuDepthBuffer[i] = values[i];
        }
        rainfall::renderer::publishDepthSamples(sparseCount, s_depthDownloadPx[slot],
                                      s_depthDownloadPy[slot], depth);
        s_depthDownloadCount[slot] = 0;
        peekZPopDlSlot();
    }
}

static void presentOffscreen(DkCmdBuf cmdbuf, int swapchainSlot) {
    DkImageView fbView;
    dkImageViewDefaults(&fbView, &g_framebuffers[swapchainSlot]);
    DkImageView const* colorTargets[] = {&fbView};
    dkCmdBufBindRenderTargets(cmdbuf, colorTargets, 1, nullptr);

    DkViewport viewport = {0.0f, 0.0f, static_cast<float>(g_fbWidth),
                           static_cast<float>(g_fbHeight), 0.0f, 1.0f};
    DkScissor scissor = {0, 0, g_fbWidth, g_fbHeight};
    dkCmdBufSetViewports(cmdbuf, 0, &viewport, 1);
    dkCmdBufSetScissors(cmdbuf, 0, &scissor, 1);
    dkCmdBufClearColorFloat(cmdbuf, 0, DkColorMask_RGBA, 0.0f, 0.0f, 0.0f, 1.0f);

    DkImageView srcView;
    dkImageViewDefaults(&srcView, &s_offscreenColorImage);

    const int dstX0 = s_viewportX;
    const int dstY0 = static_cast<int>(g_fbHeight) - (s_viewportY + s_viewportHeight);
    const int dstX1 = s_viewportX + s_viewportWidth;
    const int dstY1 = dstY0 + s_viewportHeight;

    DkImageRect srcRect = rainfall::deko3d::dkImageRect2D(0, 0, static_cast<u32>(s_renderWidth),
                                          static_cast<u32>(s_renderHeight));
    DkImageRect dstRect = rainfall::deko3d::dkImageRect2D(static_cast<u32>(dstX0), static_cast<u32>(dstY0),
                                           static_cast<u32>(dstX1 - dstX0),
                                           static_cast<u32>(dstY1 - dstY0));

    dkCmdBufBlitImage(cmdbuf, &srcView, &srcRect, &fbView, &dstRect,
                      DkBlitFlag_FilterLinear, 0);

    dkCmdBufClearColorFloat(cmdbuf, 0, DkColorMask_A, 0.0f, 0.0f, 0.0f, 1.0f);
}

static void applyRenderScale(float scale) {
    if (scale < 1.0f) {
        scale = 1.0f;
    }
    if (scale > 4.0f) {
        scale = 4.0f;
    }
    const int newW = static_cast<int>(s_gameW * scale);
    const int newH = static_cast<int>(s_gameH * scale);
    if (newW == s_renderWidth && newH == s_renderHeight) {
        return;
    }

    recycleFrameResources();
    dkQueueWaitIdle(deko3dGetQueue());

    s_renderWidth = newW;
    s_renderHeight = newH;

    destroyOffscreenTargets();
    createOffscreenTargets();
    createDepthToIA8Pipeline();
    registerOffscreenDepthSampling();

    free(s_cpuDepthBuffer);
    s_peekZWidth = static_cast<u32>(s_renderWidth);
    s_peekZHeight = static_cast<u32>(s_renderHeight);
    s_cpuDepthBuffer = static_cast<float*>(calloc(rainfall::gpu::kPeekzMax, sizeof(float)));
    for (u32 i = 0; i < rainfall::gpu::kPeekzMax; i++) {
        s_cpuDepthBuffer[i] = 1.0f;
        g_rfRenderState.peekZSparseDepth[i] = 1.0f;
    }

    g_rfRenderState.renderWidth = s_renderWidth;
    g_rfRenderState.renderHeight = s_renderHeight;
    g_rfRenderState.cpuDepthBuffer = s_cpuDepthBuffer;
    g_rfRenderState.peekZWidth = s_peekZWidth;
    g_rfRenderState.peekZHeight = s_peekZHeight;

    if (g_rfBackend) {
        g_rfBackend->setWindowViewport(0, 0, s_renderWidth, s_renderHeight);
    }
    s_flushVpW = s_renderWidth;
    s_flushVpH = s_renderHeight;
}

static void processFrame(rainfall::gpu::FrameData* frameData) {
    if (!frameData || !g_graphicsReady) {
        return;
    }

    recycleFrameResources();
    resolvePendingDepthReadback();

    refreshWindowViewportFromWindow();

    const float pendingScale = s_pendingRenderScale.exchange(-1.0f, std::memory_order_acquire);
    if (pendingScale >= 0.0f) {
        applyRenderScale(pendingScale);
    }

    rainfall::deko3d::setInstancingAllowed(true);

    s_lastPreMergeCount = frameData->commandCount;
    s_lastVertexBytes = frameData->cpuWriteOffset;
    finalizeCommands(frameData);
    mergeCommands(frameData);
    deko3dDiagBeginFrame(frameData);
    s_lastDrawCount = frameData->commandCount;
    g_rfRenderState.lastDrawCount = s_lastDrawCount;
    g_rfRenderState.lastPreMergeCount = s_lastPreMergeCount;
    g_rfRenderState.lastVertexBytes = s_lastVertexBytes;

    if (frameData->commandCount > 0) {
        uploadFrameVertices(frameData);
    }
    rainfall::deko3d::flushPersistentVertexUploads();

    rainfall::deko3d::textureFlushUploads();
    primeFrameEFBTextures(frameData);

    const float clearR = frameData->clearColor[0];
    const float clearG = frameData->clearColor[1];
    const float clearB = frameData->clearColor[2];
    const float clearA = frameData->clearColor[3];

    const bool hasEFBCopies = frameData->efbCopyCount > 0;
    if (frameData->commandCount > 0 && s_pipelinesReady) {
        rainfall::deko3d::invalidateCachedDrawState();
        rainfall::deko3d::prepareUniformStreamsForFrame(frameData);
        if (!hasEFBCopies) {
            rainfall::deko3d::prepareDrawCommandRange(frameData, 0, frameData->commandCount);
        }
    }

    if (hasEFBCopies && s_pipelinesReady) {
        u32 cmdStart = 0;
        u32 efbIdx = 0;
        bool firstPass = true;
        bool efbClearPending = false;
        u16 efbClearX = 0;
        u16 efbClearY = 0;
        u16 efbClearW = 0;
        u16 efbClearH = 0;
        float efbClearR = 0.0f;
        float efbClearG = 0.0f;
        float efbClearB = 0.0f;
        float efbClearA = 0.0f;

        while (cmdStart < frameData->commandCount || efbIdx < frameData->efbCopyCount) {
            u32 curEfb = rainfall::efb::kSplitNone;
            u32 cmdEnd = rainfall::efb::splitFindNext(frameData->efbCopies, frameData->efbCopyCount,
                                            frameData->commandCount, cmdStart, efbIdx, &curEfb);

            if (cmdStart < cmdEnd) {
                rainfall::deko3d::prepareDrawCommandRange(frameData, cmdStart, cmdEnd);
                if (efbClearPending) {
                    clearOffscreenEFBRegion(deko3dGetCmdBuf(), efbClearX, efbClearY, efbClearW,
                                            efbClearH, efbClearR, efbClearG, efbClearB,
                                            efbClearA);
                }
                flushDrawRangeToOffscreen(frameData, cmdStart, cmdEnd, firstPass, clearR, clearG,
                                          clearB, clearA);
                firstPass = false;
                efbClearPending = false;
            } else if (firstPass || efbClearPending) {
                if (efbClearPending) {
                    clearOffscreenEFBRegion(deko3dGetCmdBuf(), efbClearX, efbClearY, efbClearW,
                                            efbClearH, efbClearR, efbClearG, efbClearB,
                                            efbClearA);
                } else {
                    clearOffscreen(deko3dGetCmdBuf(), clearR, clearG, clearB, clearA);
                }
                firstPass = false;
                efbClearPending = false;
            }

            if (curEfb != rainfall::efb::kSplitNone) {
                const rainfall::gpu::EFBCopyCmd& efb = frameData->efbCopies[curEfb];
                const u32 destTexIndex = static_cast<u32>(
                    reinterpret_cast<uintptr_t>(
                        rainfall::deko3d::efbGetOrCreate(efb.destPtr, efb.dstW, efb.dstH, efb.isDepth)));
                rainfall::deko3d::efbNoteIsCtf(efb.destPtr, efb.isCtf);

                DkCmdBuf cmdbuf = deko3dGetCmdBuf();
                dkCmdBufBarrier(cmdbuf, DkBarrier_Primitives, DkInvalidateFlags_Image);
                dkCmdBufBindRenderTargets(cmdbuf, nullptr, 0, nullptr);

                if (efb.isDepth) {
                    executeDepthCopyIA8(efb, destTexIndex);
                } else {
                    executeColorCopyBlit(efb, destTexIndex);
                }
                dkCmdBufBarrier(cmdbuf, DkBarrier_Primitives, DkInvalidateFlags_Image);
                rainfall::deko3d::invalidateRasterStateAfterPass();

                if (efb.clear) {
                    efbClearPending = true;
                    efbClearX = efb.srcX;
                    efbClearY = efb.srcY;
                    efbClearW = efb.srcW;
                    efbClearH = efb.srcH;
                    efbClearR = efb.clearR / 255.0f;
                    efbClearG = efb.clearG / 255.0f;
                    efbClearB = efb.clearB / 255.0f;
                    efbClearA = efb.clearA / 255.0f;
                }
                efbIdx = curEfb + 1;
                cmdStart = cmdEnd;
            } else {
                cmdStart = cmdEnd;
                break;
            }
        }

        if (cmdStart < frameData->commandCount) {
            rainfall::deko3d::prepareDrawCommandRange(frameData, cmdStart, frameData->commandCount);
            if (efbClearPending) {
                clearOffscreenEFBRegion(deko3dGetCmdBuf(), efbClearX, efbClearY, efbClearW,
                                        efbClearH, efbClearR, efbClearG, efbClearB, efbClearA);
            }
            flushDrawRangeToOffscreen(frameData, cmdStart, frameData->commandCount, false, 0.0f,
                                      0.0f, 0.0f, 0.0f);
        }
    } else if (frameData->commandCount > 0 && s_pipelinesReady) {
        flushDrawRangeToOffscreen(frameData, 0, frameData->commandCount, true, clearR, clearG,
                                  clearB, clearA);
    } else {
        clearOffscreen(deko3dGetCmdBuf(), clearR, clearG, clearB, clearA);
    }

    const int slot = dkQueueAcquireImage(deko3dGetQueue(), g_swapchain);
    if (slot < 0) {
        deko3dResetCmdBuf();
        rainfall::deko3d::textureStagingReset();
        s_frameResourcesNeedReset = false;
        return;
    }

    dkCmdBufBarrier(deko3dGetCmdBuf(), DkBarrier_Primitives, DkInvalidateFlags_Image);
    const int dlSlot = peekZAcquireDlSlot();
    if (dlSlot >= 0 && frameData->peekZRequestCount > 0) {
        recordDepthReadbackCopies(deko3dGetCmdBuf(), frameData, dlSlot);
    }
    presentOffscreen(deko3dGetCmdBuf(), slot);
    rainfall::deko3d::signalUniformStreamFences(deko3dGetCmdBuf());
    signalFrameFence(deko3dGetCmdBuf());

    DkCmdList frameList = dkCmdBufFinishList(deko3dGetCmdBuf());
    dkQueueSubmitCommands(deko3dGetQueue(), frameList);

    if (s_onDeko3dPresentOverlay) {
        DkImageView overlayView;
        dkImageViewDefaults(&overlayView, &g_framebuffers[slot]);
        s_onDeko3dPresentOverlay(&overlayView, static_cast<int>(g_fbWidth),
                                 static_cast<int>(g_fbHeight));
        rainfall::deko3d::invalidateCachedDrawState();
    }

    dkQueuePresentImage(deko3dGetQueue(), g_swapchain, slot);

    s_frameResourcesNeedReset = true;

    rainfall::texturecache::flushDeferred();
    if (g_rfBackend) {
        g_rfBackend->efbFlushDeferredDestroy();
    }
}

static void onWindowEvent(void* event, void* userdata) {
    (void)userdata;
    if (s_onEvent) {
        s_onEvent(event);
    }
}

} // namespace

void deko3dGraphicsInitialize(NWindow* window, u32 width, u32 height) {
    if (g_graphicsReady) {
        return;
    }

    g_fbWidth = width > 0 ? width : 1280;
    g_fbHeight = height > 0 ? height : 720;

    DkDevice device = deko3dGetDevice();

    DkImageLayoutMaker imageLayoutMaker;
    dkImageLayoutMakerDefaults(&imageLayoutMaker, device);
    imageLayoutMaker.flags = DkImageFlags_UsageRender | DkImageFlags_UsagePresent |
                             DkImageFlags_Usage2DEngine;
    imageLayoutMaker.format = DkImageFormat_RGBA8_Unorm;
    imageLayoutMaker.dimensions[0] = g_fbWidth;
    imageLayoutMaker.dimensions[1] = g_fbHeight;

    DkImageLayout framebufferLayout;
    dkImageLayoutInitialize(&framebufferLayout, &imageLayoutMaker);

    u32 framebufferSize = static_cast<u32>(dkImageLayoutGetSize(&framebufferLayout));
    u32 framebufferAlign = dkImageLayoutGetAlignment(&framebufferLayout);
    framebufferSize = deko3dAlignMemBlockSize(alignUpU32(framebufferSize, framebufferAlign));

    g_framebufferMemBlock =
        deko3dCreateMemBlock(kFramebufferCount * framebufferSize,
                             DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image, "framebuffers");
    if (!g_framebufferMemBlock) {
        return;
    }

    DkImage const* swapchainImages[kFramebufferCount];
    for (u32 i = 0; i < kFramebufferCount; i++) {
        swapchainImages[i] = &g_framebuffers[i];
        dkImageInitialize(&g_framebuffers[i], &framebufferLayout, g_framebufferMemBlock,
                          i * framebufferSize);
    }

    DkSwapchainMaker swapchainMaker;
    dkSwapchainMakerDefaults(&swapchainMaker, device, window, swapchainImages, kFramebufferCount);
    g_swapchain = dkSwapchainCreate(&swapchainMaker);

    g_graphicsReady = true;
}

void deko3dGraphicsUpdate() {
    /* Present path is merged into backend::Deko3d::endFrame via processFrame. */
}

void deko3dGraphicsShutdown() {
    if (!g_graphicsReady) {
        return;
    }

    dkQueueWaitIdle(deko3dGetQueue());
    dkSwapchainDestroy(g_swapchain);
    deko3dDestroyMemBlock(g_framebufferMemBlock);
    g_swapchain = nullptr;
    g_framebufferMemBlock = nullptr;
    g_graphicsReady = false;
}

bool rainfall::backend::Deko3d::init(const rainfall::backend::InitParams* params) {
    if (s_initialized) {
        return true;
    }
    if (!params) {
        return false;
    }

    s_initParams = *params;
    s_onEvent = params->onEvent;
    s_getClearColor = params->getClearColor;
    s_onDeko3dPresentOverlay = params->onDeko3dPresentOverlay;

    const int gameW = params->gameWidth > 0 ? params->gameWidth : 640;
    const int gameH = params->gameHeight > 0 ? params->gameHeight : 480;
    const int winW = params->windowWidth > 0 ? params->windowWidth : 1280;
    const int winH = params->windowHeight > 0 ? params->windowHeight : 720;

    const int renderW = gameW;
    const int renderH = gameH;
    s_gameW = renderW;
    s_gameH = gameH;
    s_gameAspectRatio.store(static_cast<float>(renderW) / static_cast<float>(renderH),
                            std::memory_order_relaxed);

    float scale = params->renderScale;
    if (scale < 1.0f) {
        scale = 1.0f;
    }
    if (scale > 4.0f) {
        scale = 4.0f;
    }
    s_renderWidth = static_cast<int>(renderW * scale);
    s_renderHeight = static_cast<int>(renderH * scale);
    s_windowWidth = winW;
    s_windowHeight = winH;

    g_rfRenderState.gameWidth = s_gameW;
    g_rfRenderState.gameHeight = s_gameH;
    g_rfRenderState.renderWidth = s_renderWidth;
    g_rfRenderState.renderHeight = s_renderHeight;
    g_rfRenderState.windowWidth = s_windowWidth;
    g_rfRenderState.windowHeight = s_windowHeight;
    g_rfRenderState.gameAspectRatio = s_gameAspectRatio.load(std::memory_order_relaxed);
    g_rfRenderState.depthIsSampleable = false;
    g_rfRenderState.hasStencil = false;
    g_rfRenderState.cpuDepthBuffer = nullptr;
    g_rfRenderState.peekZWidth = 0;
    g_rfRenderState.peekZHeight = 0;

    if (!rainfall::window::initSubsystem()) {
        fprintf(stderr, "[deko3d] window::initSubsystem failed\n");
        return false;
    }

    const u32 windowFlags = rainfall::window_flags::Resizable;
    const char* title = params->windowTitle ? params->windowTitle : "Rainfall";
    if (!s_window.create(title, winW, winH, windowFlags)) {
        fprintf(stderr, "[deko3d] Window::create failed\n");
        rainfall::window::quitSubsystem();
        return false;
    }

    rainfall::window::setActive(&s_window);

    deko3dContextInit();
    if (!deko3dContextIsReady()) {
        fprintf(stderr, "[deko3d] deko3dContextInit failed\n");
        s_window.destroy();
        rainfall::window::setActive(nullptr);
        rainfall::window::quitSubsystem();
        return false;
    }

    NWindow* nativeWindow = static_cast<NWindow*>(s_window.getNativeHandle());
    deko3dGraphicsInitialize(nativeWindow, static_cast<u32>(winW), static_cast<u32>(winH));

    deko3dShaderSetCacheDir(params->shaderCacheDir);

    createOffscreenTargets();
    createDepthToIA8Pipeline();

    s_peekZWidth = static_cast<u32>(s_renderWidth);
    s_peekZHeight = static_cast<u32>(s_renderHeight);
    s_cpuDepthBuffer = static_cast<float*>(calloc(rainfall::gpu::kPeekzMax, sizeof(float)));
    if (!s_cpuDepthBuffer) {
        fprintf(stderr, "[deko3d] failed to allocate CPU depth buffer\n");
        shutdown();
        return false;
    }
    for (u32 i = 0; i < rainfall::gpu::kPeekzMax; i++) {
        s_cpuDepthBuffer[i] = 1.0f;
        g_rfRenderState.peekZSparseDepth[i] = 1.0f;
    }

    peekZResetDlRing();
    for (int i = 0; i < kPeekZDlSlots; i++) {
        ensureDepthReadbackBuffer(i, rainfall::gpu::kPeekzMax * sizeof(float));
    }

    rainfall::frame::init(&s_frameData, rainfall::gpu::kRingBufferSize, rainfall::gpu::kUniformBufferSize,
                   rainfall::gpu::kMaxDrawCommands);
    reset(&s_frameData);
    snapshotFrameClearColor(&s_frameData);
    g_rfRenderState.frameData = &s_frameData;
    rainfall::gpu::setGPUFrameData(&s_frameData);

    rainfall::deko3d::backendBootstrapInit();
    rainfall::deko3d::setGameBase(static_cast<float>(gameW), static_cast<float>(gameH));
    shaderInit();
    registerOffscreenDepthSampling();

    setWindowViewport(0, 0, s_renderWidth, s_renderHeight);
    s_flushVpX = 0;
    s_flushVpY = 0;
    s_flushVpW = s_renderWidth;
    s_flushVpH = s_renderHeight;
    recalculateViewport(s_windowWidth, s_windowHeight);

    g_rfRenderState.depthIsSampleable = true;
    g_rfRenderState.hasStencil = false;
    g_rfRenderState.cpuDepthBuffer = s_cpuDepthBuffer;
    g_rfRenderState.peekZWidth = s_peekZWidth;
    g_rfRenderState.peekZHeight = s_peekZHeight;

    float cr = 0.0f;
    float cg = 0.0f;
    float cb = 0.0f;
    float ca = 1.0f;
    if (s_getClearColor) {
        s_getClearColor(&cr, &cg, &cb, &ca);
    }
    clearOffscreen(deko3dGetCmdBuf(), cr, cg, cb, ca);
    DkCmdList initClear = dkCmdBufFinishList(deko3dGetCmdBuf());
    dkQueueSubmitCommands(deko3dGetQueue(), initClear);
    dkQueueWaitIdle(deko3dGetQueue());
    deko3dResetCmdBuf();

    s_pipelinesReady = true;
    s_initialized = true;
    return true;
}

void rainfall::backend::Deko3d::shutdown() {
    if (!s_initialized) {
        return;
    }

    recycleFrameResources();
    dkQueueWaitIdle(deko3dGetQueue());

    rainfall::texturecache::flushDeferred();
    rainfall::deko3d::textureFlushDeferredDestroy();
    rainfall::deko3d::backendBootstrapShutdown();
    shaderShutdown();

    destroyDepthToIA8Pipeline();
    destroyOffscreenTargets();

    for (int i = 0; i < kPeekZDlSlots; i++) {
        if (s_depthReadbackMem[i]) {
            deko3dDestroyMemBlock(s_depthReadbackMem[i]);
            s_depthReadbackMem[i] = nullptr;
        }
        s_depthReadbackCapacity[i] = 0;
        s_depthDownloadCount[i] = 0;
    }
    peekZResetDlRing();

    if (s_cpuDepthBuffer) {
        free(s_cpuDepthBuffer);
        s_cpuDepthBuffer = nullptr;
    }

    deko3dGraphicsShutdown();
    deko3dContextShutdown();

    rainfall::frame::shutdown(&s_frameData);

    s_window.destroy();
    rainfall::window::setActive(nullptr);
    rainfall::window::quitSubsystem();

    g_rfRenderState.frameData = nullptr;
    g_rfRenderState.cpuDepthBuffer = nullptr;
    rainfall::gpu::setGPUFrameData(nullptr);

    s_frameFenceValid = false;
    s_frameResourcesNeedReset = false;
    s_pipelinesReady = false;
    s_initialized = false;
}

bool rainfall::backend::Deko3d::beginFrame() {
    if (!s_initialized) {
        return false;
    }
    reset(&s_frameData);
    snapshotFrameClearColor(&s_frameData);
    return true;
}

void rainfall::backend::Deko3d::endFrame() {
    if (!s_initialized) {
        return;
    }
    snapshotFrameClearColor(&s_frameData);
    processFrame(&s_frameData);
    rainfall::deko3d::setInstancingAllowed(true);
}

bool rainfall::backend::Deko3d::processEvents() {
    if (!s_initialized) {
        return false;
    }
    const bool alive = rainfall::window::pollEvent(onWindowEvent, nullptr);
    return alive;
}

void rainfall::backend::Deko3d::setWindowViewport(int x, int y, int w, int h) {
    s_flushVpX = x;
    s_flushVpY = y;
    s_flushVpW = w;
    s_flushVpH = h;
}

void rainfall::backend::Deko3d::setGameAspectRatio(float aspect) {
    if (aspect > 0.01f) {
        s_gameAspectRatio.store(aspect, std::memory_order_relaxed);
        g_rfRenderState.gameAspectRatio = aspect;
    }
}

bool rainfall::backend::Deko3d::depthIsSampleable() {
    return g_rfRenderState.depthIsSampleable;
}

bool rainfall::backend::Deko3d::hasStencil() {
    return g_rfRenderState.hasStencil;
}

float* rainfall::backend::Deko3d::getCPUDepthBuffer() {
    return g_rfRenderState.cpuDepthBuffer;
}

u32 rainfall::backend::Deko3d::getDepthBufferWidth() {
    return g_rfRenderState.peekZWidth;
}

u32 rainfall::backend::Deko3d::getDepthBufferHeight() {
    return g_rfRenderState.peekZHeight;
}

void rainfall::backend::Deko3d::getStats(u32* drawCount, u32* preMergeCount, u32* vertexBytes) {
    if (drawCount) {
        *drawCount = g_rfRenderState.lastDrawCount;
    }
    if (preMergeCount) {
        *preMergeCount = g_rfRenderState.lastPreMergeCount;
    }
    if (vertexBytes) {
        *vertexBytes = g_rfRenderState.lastVertexBytes;
    }
}

rainfall::gpu::Handle rainfall::backend::Deko3d::getNativeDevice() {
    return static_cast<rainfall::gpu::Handle>(reinterpret_cast<uintptr_t>(deko3dGetDevice()));
}
