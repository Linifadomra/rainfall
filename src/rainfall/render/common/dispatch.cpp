#include "rainfall/render/backend.h"
#include "rainfall/render/rf_host_alloc.h"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/render/rf/post_process.h"
#include "rainfall/render/rf/widescreen.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/window.h"
#include "rainfall/profiling.h"
#include "rainfall/log.h"
#include <atomic>
#include <vector>
#include <mutex>
#include <string.h>

IRFBackend*            g_rfBackend     = nullptr;
extern "C" {
RFRendererSharedState  g_rfRenderState = {0};
}

static std::atomic<u32> g_rfRendererResourceGeneration{0};
std::atomic<int> s_pendingVSync = -1;
std::atomic<float> s_pendingRenderScale = -1.0f;
static std::atomic<int> s_windowMode{RF_WINDOW_MODE_WINDOWED};
static std::atomic<bool> s_mirrorMode{false};
static std::atomic<bool> s_frameRecording{false};
static std::mutex s_depthCacheMutex;

static RFWindow* g_rfActiveWindow = nullptr;

extern "C" void rfRendererResetDepthCache(void) {
    std::lock_guard<std::mutex> lock(s_depthCacheMutex);
    g_rfRenderState.peekZSparseCount = 0;
    memset(g_rfRenderState.peekZSparsePx, 0,
           sizeof(g_rfRenderState.peekZSparsePx));
    memset(g_rfRenderState.peekZSparsePyTop, 0,
           sizeof(g_rfRenderState.peekZSparsePyTop));
    for (float& depth : g_rfRenderState.peekZSparseDepth) {
        depth = 1.0f;
    }
}

extern "C" void rfSetActiveWindow(RFWindow* window) {
    g_rfActiveWindow = window;
}

RFWindow& rfRendererGetWindow(void) {
    static RFWindow s_fallback;
    return g_rfActiveWindow ? *g_rfActiveWindow : s_fallback;
}

static void rfFillBackendInitParams(const RFRendererConfig* cfg,
                                    RFBackendInitParams*     out) {
    memset(out, 0, sizeof(*out));
    out->gameWidth     = cfg->gameWidth     ? cfg->gameWidth     : 640;
    out->gameHeight    = cfg->gameHeight    ? cfg->gameHeight    : 480;
    out->windowWidth   = cfg->windowWidth   ? cfg->windowWidth   : out->gameWidth;
    out->windowHeight  = cfg->windowHeight  ? cfg->windowHeight  : out->gameHeight;
    out->renderScale   = cfg->renderScale > 0.0f ? cfg->renderScale : 1.0f;
    out->windowMode    = cfg->windowMode;
    out->windowTitle   = cfg->windowTitle   ? cfg->windowTitle   : "Rainfall";
    out->shaderCacheDir = cfg->shaderCacheDir ? cfg->shaderCacheDir : "";
    out->gpuDriver     = cfg->gpuDriver;
    out->window        = cfg->hostWindow;
    out->getClearColor = cfg->getClearColor;
    out->onEvent       = (void (*)(void*))cfg->onEvent;
    out->onSwapchainOverlay = (void*)cfg->onSwapchainOverlay;
    out->onDepthEFBCopy = (void*)cfg->onDepthEFBCopy;
    out->onGLPresentOverlay = cfg->onGLPresentOverlay;
    out->onDeko3dPresentOverlay = cfg->onDeko3dPresentOverlay;
    out->onRenderThreadStart = cfg->onRenderThreadStart;
    out->renderThreadUserData = cfg->renderThreadUserData;
}

static const char* rfBackendChoiceName(RFBackendChoice c) {
    switch (c) {
        case RF_BACKEND_CHOICE_AUTO:    return "auto";
        case RF_BACKEND_CHOICE_SDL3GPU: return "sdl3gpu";
        case RF_BACKEND_CHOICE_OPENGL:  return "opengl";
        case RF_BACKEND_CHOICE_DEKO3D:  return "deko3d";
        case RF_BACKEND_CHOICE_C3D:     return "c3d";
    }
    return "?";
}

IRFBackend* rfBackendSelect(RFBackendChoice          choice,
                            const RFBackendInitParams* params) {
    IRFBackend* backend = nullptr;

#if HAS_C3D_BACKEND
    if (choice == RF_BACKEND_CHOICE_C3D || choice == RF_BACKEND_CHOICE_AUTO) {
        backend = rfBackendCreate_C3D();
        if (backend) {
            if (backend->init(params)) {
                RF_INFO("render", "backend = %s", backend->name);
                return backend;
            }
            backend->shutdown();
            backend = nullptr;
            if (choice == RF_BACKEND_CHOICE_C3D) {
                RF_ERROR("render", "hardcoded backend 'c3d' failed to init");
                return nullptr;
            }
        } else if (choice == RF_BACKEND_CHOICE_C3D) {
            RF_ERROR("render", "backend 'c3d' is not built into this binary");
            return nullptr;
        }
    }
#endif

#if HAS_SDL3_GPU
    if (choice == RF_BACKEND_CHOICE_SDL3GPU || choice == RF_BACKEND_CHOICE_AUTO) {
        backend = rfBackendCreate_SDL3();
        if (backend) {
            if (backend->init(params)) {
                RF_INFO("render", "backend = %s", backend->name);
                return backend;
            }
            backend->shutdown();
            backend = nullptr;
            if (choice == RF_BACKEND_CHOICE_SDL3GPU) {
                RF_ERROR("render", "hardcoded backend 'sdl3gpu' failed to init");
                return nullptr;
            }
        } else if (choice == RF_BACKEND_CHOICE_SDL3GPU) {
            RF_ERROR("render", "backend 'sdl3gpu' is not built into this binary");
            return nullptr;
        }
    }
#endif

#if HAS_OPENGL_BACKEND
    if (choice == RF_BACKEND_CHOICE_OPENGL || choice == RF_BACKEND_CHOICE_AUTO) {
        backend = rfBackendCreate_GL();
        if (backend) {
            if (backend->init(params)) {
                RF_INFO("render", "backend = %s", backend->name);
                return backend;
            }
            backend->shutdown();
            backend = nullptr;
            if (choice == RF_BACKEND_CHOICE_OPENGL) {
                RF_ERROR("render", "hardcoded backend 'opengl' failed to init");
                return nullptr;
            }
        } else if (choice == RF_BACKEND_CHOICE_OPENGL) {
            RF_ERROR("render", "backend 'opengl' is not built into this binary");
            return nullptr;
        }
    }
#endif

#if HAS_DEKO3D_BACKEND
    if (choice == RF_BACKEND_CHOICE_DEKO3D || choice == RF_BACKEND_CHOICE_AUTO) {
        backend = rfBackendCreate_Deko3d();
        if (backend) {
            if (backend->init(params)) {
                printf("[rainfall] backend = %s\n", backend->name);
                return backend;
            }
            backend->shutdown();
            backend = nullptr;
            if (choice == RF_BACKEND_CHOICE_DEKO3D) {
                fprintf(stderr,
                        "[rainfall] hardcoded backend 'deko3d' failed to init\n");
                return nullptr;
            }
        } else if (choice == RF_BACKEND_CHOICE_DEKO3D) {
            fprintf(stderr,
                    "[rainfall] backend 'deko3d' is not built into this binary\n");
            return nullptr;
        }
    }
#endif

    if (choice == RF_BACKEND_CHOICE_AUTO) {
        RF_ERROR("render", "auto-detect failed: no backend could initialize");
    } else {
        RF_ERROR("render", "unknown backend choice: %s",
                 rfBackendChoiceName(choice));
    }
    return nullptr;
}

extern "C" bool rfRendererSetVSync(bool enabled) {
    s_pendingVSync.store(enabled ? 1 : 0, std::memory_order_release);
    return true;
}

extern "C" void rfRendererSetMirrorMode(bool enabled) {
    s_mirrorMode.store(enabled, std::memory_order_release);
}

extern "C" bool rfRendererIsMirrorModeEnabled(void) {
    if (s_frameRecording.load(std::memory_order_acquire)) {
        RFGPUFrameData* frameData = rfRendererGetFrameData();
        if (frameData) return frameData->mirrorMode != 0;
    }
    return s_mirrorMode.load(std::memory_order_acquire);
}

extern "C" void rfRendererPublishDepthSamples(u32 count, const s16* px,
                                                const s16* py,
                                                const float* depth) {
    if (count == 0 || !px || !py || !depth) return;

    const u32 capacity = (u32)(sizeof(g_rfRenderState.peekZSparseDepth) /
                               sizeof(g_rfRenderState.peekZSparseDepth[0]));
    if (count > capacity) count = capacity;

    std::lock_guard<std::mutex> lock(s_depthCacheMutex);
    for (u32 i = 0; i < count; i++) {
        g_rfRenderState.peekZSparsePx[i] = (u32)px[i];
        g_rfRenderState.peekZSparsePyTop[i] = (u32)py[i];
        g_rfRenderState.peekZSparseDepth[i] = depth[i];
    }
    g_rfRenderState.peekZSparseCount = count;
}

extern "C" u32 rfRendererCopyPublishedDepthSamples(u32 capacity, u32* px,
                                                     u32* py, float* depth) {
    std::lock_guard<std::mutex> lock(s_depthCacheMutex);
    u32 count = g_rfRenderState.peekZSparseCount;
    if (count > capacity) count = capacity;
    if (count > 0 && px) {
        memcpy(px, g_rfRenderState.peekZSparsePx, count * sizeof(px[0]));
    }
    if (count > 0 && py) {
        memcpy(py, g_rfRenderState.peekZSparsePyTop, count * sizeof(py[0]));
    }
    if (count > 0 && depth) {
        memcpy(depth, g_rfRenderState.peekZSparseDepth,
               count * sizeof(depth[0]));
    }
    return count;
}

extern "C" bool rfRendererInit(const RFRendererConfig* config) {
    if (!config) return false;
    if (g_rfBackend) {
        RF_WARN("render", "rfRendererInit called twice");
        return false;
    }

    rfRendererResetDepthCache();

    g_rfRenderState.gameWidth        = config->gameWidth   ? config->gameWidth   : 640;
    g_rfRenderState.gameHeight       = config->gameHeight  ? config->gameHeight  : 480;
    g_rfRenderState.windowWidth      = config->windowWidth ? config->windowWidth : g_rfRenderState.gameWidth;
    g_rfRenderState.windowHeight     = config->windowHeight ? config->windowHeight : g_rfRenderState.gameHeight;
    g_rfRenderState.renderWidth      = (int)(g_rfRenderState.gameWidth  * (config->renderScale > 0.0f ? config->renderScale : 1.0f));
    g_rfRenderState.renderHeight     = (int)(g_rfRenderState.gameHeight * (config->renderScale > 0.0f ? config->renderScale : 1.0f));
    g_rfRenderState.gameAspectRatio  = (float)g_rfRenderState.gameWidth / (float)g_rfRenderState.gameHeight;

    RFBackendInitParams params;
    rfFillBackendInitParams(config, &params);

    g_rfBackend = rfBackendSelect(config->backendChoice, &params);
    if (!g_rfBackend) {
        fprintf(stderr, "[rainfall] rfRendererInit backend select failed\n");
        fflush(stderr);
        return false;
    }

    rfRendererSetMirrorMode(config->mirrorMode);
    rfPostProcessInit();

    g_rfRendererResourceGeneration++;
    if (g_rfRendererResourceGeneration == 0) {
        g_rfRendererResourceGeneration = 1;
    }
    g_rfRenderState.initialized = true;
    s_windowMode.store(config->windowMode, std::memory_order_relaxed);
    return true;
}

extern "C" void rfRendererShutdown(void) {
    rfPostProcessShutdown();
    if (g_rfBackend) {
        g_rfBackend->shutdown();
        g_rfBackend = nullptr;
    }
    g_rfRenderState.initialized = false;
    s_frameRecording.store(false, std::memory_order_release);
    rfRendererResetDepthCache();
    rfRendererSetMirrorMode(false);
}

extern "C" bool rfRendererBeginFrame(void) {
    RF_ZONE_NAMED("rfRendererBeginFrame");
    if (!g_rfBackend) return false;
    rfWidescreenUpdate();
    if (!g_rfBackend->beginFrame()) return false;

    RFGPUFrameData* frameData = rfRendererGetFrameData();
    if (!frameData) return false;
    frameData->mirrorMode = s_mirrorMode.load(std::memory_order_acquire) ? 1 : 0;
    s_frameRecording.store(true, std::memory_order_release);
    return true;
}

extern "C" void rfRendererEndFrame(void) {
    RF_ZONE_NAMED("rfRendererEndFrame");
    if (!g_rfBackend) return;
    s_frameRecording.store(false, std::memory_order_release);
    g_rfBackend->endFrame();
}

bool IRFBackend::frameIsDiscardable(const RFGPUFrameData* frame) const {
    return frame == nullptr || frame->efbCopyCount == 0;
}

extern "C" bool rfRendererDiscardFrame(void) {
    RF_ZONE_NAMED("rfRendererDiscardFrame");
    if (!g_rfBackend) return false;
    RFGPUFrameData* frameData = rfRendererGetFrameData();
    if (!g_rfBackend->frameIsDiscardable(frameData)) {
        rfRendererEndFrame();
        return false;
    }
    s_frameRecording.store(false, std::memory_order_release);
    g_rfBackend->discardFrame();
    return true;
}

extern "C" bool rfRendererProcessEvents(void) {
    if (!g_rfBackend) return false;
    return g_rfBackend->processEvents();
}

extern "C" int  rfRendererGetRenderWidth(void)  { return g_rfRenderState.renderWidth;  }
extern "C" int  rfRendererGetRenderHeight(void) { return g_rfRenderState.renderHeight; }
extern "C" int  rfRendererGetWindowWidth(void)  { return g_rfRenderState.windowWidth;  }
extern "C" int  rfRendererGetWindowHeight(void) { return g_rfRenderState.windowHeight; }
extern "C" int  rfRendererGetGameWidth(void)    { return g_rfRenderState.gameWidth;    }
extern "C" int  rfRendererGetGameHeight(void)   { return g_rfRenderState.gameHeight;   }

extern "C" void rfRendererGetViewport(int* x, int* y, int* w, int* h) {
    if (x) *x = g_rfRenderState.viewportX;
    if (y) *y = g_rfRenderState.viewportY;
    if (w) *w = g_rfRenderState.viewportWidth;
    if (h) *h = g_rfRenderState.viewportHeight;
}

extern "C" bool rfRendererIsInitialized(void)   { return g_rfRenderState.initialized;       }
extern "C" const char* rfRendererGetBackend(void) { return g_rfRenderState.backendName;      }
extern "C" bool rfRendererDepthIsSampleable(void) { return g_rfRenderState.depthIsSampleable; }
extern "C" bool rfRendererHasStencil(void)      { return g_rfRenderState.hasStencil;        }

extern "C" float* rfRendererGetCPUDepthBuffer(void) { return g_rfRenderState.cpuDepthBuffer; }
extern "C" u32 rfRendererGetDepthBufferWidth(void)  { return g_rfRenderState.peekZWidth;     }
extern "C" u32 rfRendererGetDepthBufferHeight(void) { return g_rfRenderState.peekZHeight;    }

static const int s_peekZSlotMatchDistSq = 32 * 32;

extern "C" float rfRendererReadDepth(u16 x, u16 y, bool* hit) {
    float result = 1.0f;
    int bestDistSq = 999999;
    int bestIdx = -1;

    RFGPUFrameData* frameData = rfRendererGetFrameData();
    u32 slot = frameData ? frameData->peekZRequestCount : RF_GPU_PEEKZ_MAX;

    {
        std::lock_guard<std::mutex> lock(s_depthCacheMutex);
        if (slot < g_rfRenderState.peekZSparseCount) {
            int dx = (int)g_rfRenderState.peekZSparsePx[slot] - (int)x;
            int dy = (int)g_rfRenderState.peekZSparsePyTop[slot] - (int)y;
            if (dx * dx + dy * dy <= s_peekZSlotMatchDistSq) {
                bestIdx = (int)slot;
            }
        }

        if (bestIdx == -1) {
            for (u32 i = 0; i < g_rfRenderState.peekZSparseCount; i++) {
                int dx = (int)g_rfRenderState.peekZSparsePx[i] - (int)x;
                int dy = (int)g_rfRenderState.peekZSparsePyTop[i] - (int)y;
                int distSq = dx * dx + dy * dy;
                if (distSq <= 25 && distSq < bestDistSq) {
                    bestDistSq = distSq;
                    bestIdx = (int)i;
                }
            }
        }

        if (bestIdx != -1) {
            result = g_rfRenderState.peekZSparseDepth[bestIdx];
        }
    }

    if (hit) *hit = (bestIdx != -1);

    if (frameData && frameData->peekZRequestCount < RF_GPU_PEEKZ_MAX) {
        u8 idx = frameData->peekZRequestCount++;
        frameData->peekZRequestX[idx] = (s16)x;
        frameData->peekZRequestY[idx] = (s16)y;
        frameData->needsDepthReadback = 1;
    }

    return result;
}

extern "C" void rfRendererGetStats(u32* drawCount, u32* preMergeCount, u32* vertexBytes) {
    if (drawCount)    *drawCount    = g_rfRenderState.lastDrawCount;
    if (preMergeCount) *preMergeCount = g_rfRenderState.lastPreMergeCount;
    if (vertexBytes)  *vertexBytes  = g_rfRenderState.lastVertexBytes;
}

extern "C" void rfRendererGetDebugStats(float* renderFrameMs, float* gameThreadWaitMs,
                                        u32* gameThreadWaitCount, float* renderThreadWaitMs) {
    if (renderFrameMs)       *renderFrameMs = g_rfRenderState.lastRenderFrameMs;
    if (gameThreadWaitMs)    *gameThreadWaitMs = g_rfRenderState.lastGameThreadWaitMs;
    if (gameThreadWaitCount) *gameThreadWaitCount = g_rfRenderState.lastGameThreadWaitCount;
    if (renderThreadWaitMs)  *renderThreadWaitMs = g_rfRenderState.lastRenderThreadWaitMs;
}

extern "C" void rfRendererSetGameAspectRatio(float aspect) {
    if (aspect > 0.01f) {
        g_rfRenderState.gameAspectRatio = aspect;
    }
    if (g_rfBackend) {
        g_rfBackend->setGameAspectRatio(aspect);
    }
}

static std::atomic<int> s_clipDepthRemapEnabled{0};

extern "C" void rfRendererSetClipDepthRemapEnabled(int enabled) {
    s_clipDepthRemapEnabled.store(enabled ? 1 : 0, std::memory_order_relaxed);
}

extern "C" int rfRendererClipDepthRemapEnabled(void) {
    return s_clipDepthRemapEnabled.load(std::memory_order_relaxed);
}

extern "C" void rfRendererSetWindowMode(int mode) {
    if (mode < RF_WINDOW_MODE_WINDOWED || mode > RF_WINDOW_MODE_FULLSCREEN) {
        mode = RF_WINDOW_MODE_WINDOWED;
    }
    s_windowMode.store(mode, std::memory_order_relaxed);
    if (!g_rfRenderState.initialized) {
        return;
    }
    int w = g_rfRenderState.windowWidth;
    int h = g_rfRenderState.windowHeight;
    if (w <= 0) w = 1280;
    if (h <= 0) h = 720;
    rfRendererGetWindow().applyWindowMode(static_cast<RFWindowMode>(mode), w, h);
}

extern "C" int rfRendererGetWindowMode(void) {
    return s_windowMode.load(std::memory_order_relaxed);
}

extern "C" bool rfRendererSetRenderScale(float scale) {
    s_pendingRenderScale.store(scale, std::memory_order_release);
    return true;
}

extern "C" RFGPUFrameData* rfRendererGetFrameData(void) {
    return g_rfRenderState.frameData;
}

extern "C" u32 rfRendererGetResourceGeneration(void) {
    return g_rfRendererResourceGeneration.load(std::memory_order_acquire);
}

extern "C" void rfRendererBumpResourceGeneration(void) {
    u32 next = g_rfRendererResourceGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;
    if (next == 0) {
        g_rfRendererResourceGeneration.store(1, std::memory_order_release);
    }
}

struct RFDeferredReleaseEntry {
    void (*callback)(void*);
    void* userdata;
};
static std::vector<RFDeferredReleaseEntry, RFHostAllocator<RFDeferredReleaseEntry> > s_deferredReleases;
static std::mutex s_deferredReleasesMutex;
static std::atomic<size_t> s_deferredReleasesCount{0};

extern "C" void rfDeferRelease(void (*callback)(void*), void* userdata) {
    if (!callback) return;
    {
        std::lock_guard<std::mutex> lock(s_deferredReleasesMutex);
        try {
            s_deferredReleases.push_back({callback, userdata});
        } catch (const std::bad_alloc&) {
            callback(userdata);
            return;
        }
    }
    s_deferredReleasesCount.fetch_add(1, std::memory_order_release);
}

extern "C" void rfFlushDeferredReleases(void) {
    if (s_deferredReleasesCount.load(std::memory_order_acquire) == 0) {
        return;
    }

    static std::vector<RFDeferredReleaseEntry, RFHostAllocator<RFDeferredReleaseEntry> > s_localReleases;
    s_localReleases.clear();

    {
        std::lock_guard<std::mutex> lock(s_deferredReleasesMutex);
        if (s_deferredReleases.empty()) {
            s_deferredReleasesCount.store(0, std::memory_order_release);
            return;
        }
        s_localReleases.swap(s_deferredReleases);
        s_deferredReleasesCount.store(0, std::memory_order_release);
    }
    for (const auto& entry : s_localReleases) {
        entry.callback(entry.userdata);
    }
}

static std::recursive_mutex s_gpuDeviceMutex;

extern "C" void rfGPUDeviceLock(void) {
    s_gpuDeviceMutex.lock();
}

extern "C" void rfGPUDeviceUnlock(void) {
    s_gpuDeviceMutex.unlock();
}

extern "C" void rfGPUSetCustomHLSLSources(const char* vsSource, const char* fsSource) {
    if (g_rfBackend) {
        g_rfBackend->setCustomHLSLSources(vsSource, fsSource);
    }
}

extern "C" void rfGPUSetCustomHLSLSource(const char* source) {
    rfGPUSetCustomHLSLSources(nullptr, source);
}

extern "C" void rfGPUShaderPrecompileCustomHLSLSources(const char* vsSource, const char* fsSource) {
    if (g_rfBackend) {
        g_rfBackend->precompileCustomHLSLSources(vsSource, fsSource);
    }
}

extern "C" void rfGPUShaderPrecompileCustomHLSL(const char* customHLSL) {
    rfGPUShaderPrecompileCustomHLSLSources(nullptr, customHLSL);
}
