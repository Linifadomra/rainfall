#include "rainfall/render/backend.h"
#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/gpu/viewport_math.h"
#include "rainfall/render/common/efb_copy_policy.h"
#include "rainfall/render/common/efb_poke_z.h"
#include "rainfall/render/common/efb_frame_split.h"
#include "rainfall/render/common/fog_coefs.h"
#include "rainfall/render/texture/texture_cache.h"
#include "rainfall/window.h"
#include "rainfall/platform.h"
#include "rainfall/render/common/gpu_threaded_internal.h"
#include "backend_gl_internal.h"
#include "backend_gl.h"
#include "rainfall/heap_diag.h"
#include "rainfall/log.h"
#include "rainfall/dev/dev.h"
#include "post_process_gl_internal.h"
#include "bloom_blur_gl.h"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/render/rf/post_process.h"
#include "rainfall/render/common/shader_gen_common.h"

#include <glad/glad.h>

#include <stdio.h>
#include <string.h>
#include <vector>
#include <algorithm>
#include <chrono>
#include <thread>
#include <mutex>
#include <atomic>
#include <condition_variable>
#include <string>
#include <new>

using namespace rainfall::gx::state;
using namespace rainfall::frame;

extern "C" void rfGLBackendBootstrapInit(void);
extern "C" void rfGLBackendBootstrapShutdown(void);
extern "C" void rfGLBackendSetupVertexAttribs(void);
extern "C" void rfGLFlushDrawCommandRangeInternal(unsigned int vertexBuffer,
                                                    unsigned int vertexArray,
                                                    RFGPUFrameData* frame,
                                                    u32 startCmd, u32 endCmd,
                                                    int winVpX, int winVpY,
                                                    int winVpW, int winVpH);

static bool                s_initialized    = false;
#if RAINFALL_DEV_MODE
static bool                s_devInitialized = false;
#endif
static RFBackendInitParams s_initParams     = {};
static void (*s_onEvent)(void*)             = nullptr;
static void (*s_getClearColor)(float*, float*, float*, float*) = nullptr;
static void (*s_onGLPresentOverlay)(int, int) = nullptr;

static RFWindow      s_ownedWindow;
static RFWindow*     s_window = nullptr;
static bool          s_ownsWindow = false;
static void*         s_glctx = nullptr;

static void* rfGLProcAddressLoader(const char* name) {
    return s_window ? s_window->getGLProcAddress(name) : nullptr;
}

typedef void (GLAD_API_PTR* RFGLViewportIndexedfProc)(GLuint index, GLfloat x, GLfloat y, GLfloat w, GLfloat h);
static RFGLViewportIndexedfProc s_viewportIndexedf = nullptr;

extern "C" bool rfGLSetViewportF(float x, float y, float w, float h) {
    if (!s_viewportIndexedf) return false;
    s_viewportIndexedf(0, x, y, w, h);
    return true;
}

static bool rfGLParseVersionString(const char* version, int* outMajor, int* outMinor, bool* outGles) {
    if (outMajor) *outMajor = 0;
    if (outMinor) *outMinor = 0;
    if (outGles) *outGles = false;
    if (!version) return false;

    const char* numeric = version;
    static constexpr const char* kGlesPrefix = "OpenGL ES ";
    static constexpr const char* kGlesCmPrefix = "OpenGL ES-CM ";
    static constexpr const char* kGlesClPrefix = "OpenGL ES-CL ";

    if (strncmp(version, kGlesPrefix, strlen(kGlesPrefix)) == 0) {
        numeric = version + strlen(kGlesPrefix);
        if (outGles) *outGles = true;
    } else if (strncmp(version, kGlesCmPrefix, strlen(kGlesCmPrefix)) == 0) {
        numeric = version + strlen(kGlesCmPrefix);
        if (outGles) *outGles = true;
    } else if (strncmp(version, kGlesClPrefix, strlen(kGlesClPrefix)) == 0) {
        numeric = version + strlen(kGlesClPrefix);
        if (outGles) *outGles = true;
    }

    int major = 0;
    int minor = 0;
    if (sscanf(numeric, "%d.%d", &major, &minor) != 2) return false;
    if (outMajor) *outMajor = major;
    if (outMinor) *outMinor = minor;
    return true;
}

static bool rfGLHasExtension(const char* name) {
    GLint count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; i < count; i++) {
        const char* ext = (const char*)glGetStringi(GL_EXTENSIONS, (GLuint)i);
        if (ext && strcmp(ext, name) == 0) return true;
    }
    return false;
}

static bool rfGLEnableClipControl(int major, int minor, bool isGles) {
    typedef void (GLAD_API_PTR* RFGLClipControlProc)(GLenum origin, GLenum depth);
    static constexpr GLenum kGLZeroToOne = 0x935F;

    RFGLClipControlProc clipControl = nullptr;
    if (isGles) {
        if (rfGLHasExtension("GL_EXT_clip_control")) {
            clipControl = (RFGLClipControlProc)rfGLProcAddressLoader("glClipControlEXT");
        }
    } else if (major > 4 || (major == 4 && minor >= 5) || rfGLHasExtension("GL_ARB_clip_control")) {
        clipControl = (RFGLClipControlProc)rfGLProcAddressLoader("glClipControl");
    }
    if (!clipControl) return false;

    while (glGetError() != GL_NO_ERROR) {
    }
    clipControl(GL_LOWER_LEFT, kGLZeroToOne);
    return glGetError() == GL_NO_ERROR;
}

static int   s_renderWidth   = 640;
static int   s_renderHeight  = 480;
static int   s_windowWidth   = 640;
static int   s_windowHeight  = 480;
static int   s_gameW         = 640;
static int   s_gameH         = 480;

static std::atomic<float> s_gameAspectRatio = 4.0f / 3.0f;

static int   s_viewportX      = 0;
static int   s_viewportY      = 0;
static int   s_viewportWidth  = 640;
static int   s_viewportHeight = 480;

static GLuint s_offscreenFbo      = 0;
static GLuint s_offscreenColorTex = 0;
static GLuint s_offscreenDepthTex = 0;

static GLuint s_resolveFbo       = 0;
static GLuint s_resolveColorTex  = 0;
static GLuint s_resolveDepthTex  = 0;

static GLuint s_efbCopyFbo = 0;

static GLuint s_sceneDepthSnapshotTex   = 0;
static GLuint s_sceneDepthSnapshotFbo   = 0;
static bool   s_sceneDepthSnapshotValid = false;
static GLuint s_efbSavedColorRbo        = 0;
static GLuint s_efbSavedColorFbo        = 0;

static std::mutex            s_screenshotMutex;
static RFScreenshotCallback  s_screenshotCallback = nullptr;
static void*                 s_screenshotUser     = nullptr;

bool RFBackendGL::requestScreenshot(RFScreenshotCallback callback, void* user) {
    if (!s_initialized || !callback) return false;
    std::lock_guard<std::mutex> lock(s_screenshotMutex);
    if (s_screenshotCallback) return false;
    s_screenshotCallback = callback;
    s_screenshotUser = user;
    return true;
}

static void rfGLServiceScreenshot(void) {
    RFScreenshotCallback callback = nullptr;
    void* user = nullptr;
    {
        std::lock_guard<std::mutex> lock(s_screenshotMutex);
        callback = s_screenshotCallback;
        user = s_screenshotUser;
        s_screenshotCallback = nullptr;
        s_screenshotUser = nullptr;
    }
    if (!callback || s_renderWidth <= 0 || s_renderHeight <= 0) return;

    const size_t rowBytes = (size_t)s_renderWidth * 4;
    std::vector<unsigned char> raw(rowBytes * s_renderHeight);
    std::vector<unsigned char> flipped(raw.size());
    glBindFramebuffer(GL_READ_FRAMEBUFFER, s_resolveFbo);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, s_renderWidth, s_renderHeight, GL_RGBA, GL_UNSIGNED_BYTE, raw.data());
    glBindFramebuffer(GL_FRAMEBUFFER, s_offscreenFbo);
    for (int y = 0; y < s_renderHeight; y++) {
        memcpy(&flipped[(size_t)y * rowBytes], &raw[(size_t)(s_renderHeight - 1 - y) * rowBytes], rowBytes);
    }
    callback(flipped.data(), s_renderWidth, s_renderHeight, user);
}

static GLuint s_vertexBuffers[4] = {};
static GLuint s_vaos[4]          = {};
static u32    s_vertexBufferIdx  = 0;
static GLuint s_vertexBuffer = 0;
static GLuint s_indexBufferGL = 0;
static GLuint s_vao          = 0;

static GLsync s_vertexBufferFences[4] = {};

static constexpr u64 RF_GL_VERTEX_FENCE_MAX_WAIT_NS = 100000000ULL;

static void rfGLWaitAndClearVertexBufferFence(GLsync* fence) {
    if (!fence || !*fence) return;
    const u64 deadlineNs = rfPlatformGetTicksNS() + RF_GL_VERTEX_FENCE_MAX_WAIT_NS;
    GLenum waitResult =
        glClientWaitSync(*fence, GL_SYNC_FLUSH_COMMANDS_BIT, 0);
    while (waitResult == GL_TIMEOUT_EXPIRED) {
        if (rfPlatformGetTicksNS() >= deadlineNs) break;
        std::this_thread::yield();
        waitResult =
            glClientWaitSync(*fence, GL_SYNC_FLUSH_COMMANDS_BIT, 500000ULL); // 500µs
    }
    glDeleteSync(*fence);
    *fence = nullptr;
}

static constexpr u32 RF_GL_PERSISTENT_VERTEX_PAGE_SIZE = 16u * 1024u * 1024u;
static constexpr u32 RF_GL_MAX_PERSISTENT_VERTEX_PAGES = 128u;

struct RFGLPersistentVertexPage {
    GLuint buffer = 0;
    GLuint vao = 0;
    u32 capacity = 0;
    u32 writeOffset = 0;
    u32 uploadedOffset = 0;
    std::vector<u8> shadow;
};

struct RFGLRetiredVertexPage {
    RFGLPersistentVertexPage page;
    u32 generation = 0;
    u32 index = 0;
    u64 retiredFrame = 0;
};

static constexpr u64 RF_GL_RETIRED_VERTEX_PAGE_FRAMES = 4u;

static RFGLPersistentVertexPage s_persistentVertexPages[RF_GL_MAX_PERSISTENT_VERTEX_PAGES];
static std::vector<RFGLRetiredVertexPage> s_retiredVertexPages;
static std::mutex s_persistentVertexMutex;
alignas(64) static std::atomic<u32> s_persistentVertexPageCount = 0;
alignas(64) static std::atomic<u32> s_persistentVertexGeneration = 1;
static u64 s_persistentVertexFrame = 0;

static float* s_cpuDepthBuffer = nullptr;
static u32    s_peekZWidth     = 0;
static u32    s_peekZHeight    = 0;

static constexpr int kPeekZDlSlots = 2;
static GLuint s_peekZPbo[kPeekZDlSlots] = {};
static u32    s_peekZCount[kPeekZDlSlots] = {};
static s16    s_peekZPx[kPeekZDlSlots][RF_GPU_PEEKZ_MAX] = {};
static s16    s_peekZPy[kPeekZDlSlots][RF_GPU_PEEKZ_MAX] = {};
static int    s_peekZWrite = 0;
static int    s_peekZRead = 0;
static int    s_peekZInFlight = 0;

static void peekZResetDlRing(void) {
    s_peekZWrite = 0;
    s_peekZRead = 0;
    s_peekZInFlight = 0;
}

static void peekZDestroyPbos(void) {
    for (int i = 0; i < kPeekZDlSlots; i++) {
        if (s_peekZPbo[i]) {
            glDeleteBuffers(1, &s_peekZPbo[i]);
            s_peekZPbo[i] = 0;
        }
        s_peekZCount[i] = 0;
    }
    peekZResetDlRing();
}

static void peekZCreatePbos(void) {
    peekZDestroyPbos();
    glGenBuffers(kPeekZDlSlots, s_peekZPbo);
    for (int i = 0; i < kPeekZDlSlots; i++) {
        glBindBuffer(GL_PIXEL_PACK_BUFFER, s_peekZPbo[i]);
        glBufferData(GL_PIXEL_PACK_BUFFER, RF_GPU_PEEKZ_MAX * sizeof(float), nullptr,
                     GL_STREAM_READ);
        s_peekZCount[i] = 0;
    }
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    peekZResetDlRing();
}

static int peekZAcquireDlSlot(void) {
    if (s_peekZInFlight >= kPeekZDlSlots || !s_peekZPbo[s_peekZWrite]) return -1;
    return s_peekZWrite;
}

static void peekZCommitDlSlot(void) {
    s_peekZWrite = (s_peekZWrite + 1) % kPeekZDlSlots;
    s_peekZInFlight++;
}

static void peekZPopDlSlot(void) {
    s_peekZRead = (s_peekZRead + 1) % kPeekZDlSlots;
    s_peekZInFlight--;
}

static void rfGLDestroyPokeZ(void);

static GLuint s_depthToIA8Program    = 0;
static GLuint s_depthToIA8Vao        = 0;
static GLint  s_depthToIA8_uDepthTex = -1;
static GLint  s_depthToIA8_uSrcRect  = -1;
static GLint  s_depthToIA8_uDstSize  = -1;

static RFGPUFrameTripleBuffer s_frameQueue = {};
static bool                   s_pipelinesReady = false;

static std::thread             s_renderThread = {};
static std::recursive_mutex    s_glContextMutex;
static RFGPUThreadedSubmissionState s_threadedState = {};
static thread_local int        s_glContextLockDepth = 0;

struct GFRenderThreadGuard {
    ~GFRenderThreadGuard() {
        {
            std::lock_guard<std::mutex> lock(s_threadedState.frameMutex);
            s_threadedState.renderThreadStop = true;
        }
        s_threadedState.frameCv.notify_all();
        if (s_threadedState.renderThreadRunning && s_renderThread.joinable()) {
            s_renderThread.join();
        } else if (s_renderThread.joinable()) {
            s_renderThread.detach();
        }
        s_threadedState.renderThreadRunning = false;
    }
};
static GFRenderThreadGuard s_renderThreadGuard;

static u32 s_lastDrawCount     = 0;
static u32 s_lastPreMergeCount = 0;
static u32 s_lastVertexBytes   = 0;

static int s_flushVpX = 0, s_flushVpY = 0, s_flushVpW = 640, s_flushVpH = 480;

static void recalculateViewport(int windowWidth, int windowHeight) {
    if (windowWidth <= 0 || windowHeight <= 0) return;
    const float gameAspect = s_gameAspectRatio.load(std::memory_order_relaxed);
    RFLetterboxViewport vp = rfComputeLetterboxViewport(windowWidth, windowHeight, gameAspect);

    s_viewportX      = vp.x;
    s_viewportY      = vp.y;
    s_viewportWidth  = vp.width;
    s_viewportHeight = vp.height;

    g_rfRenderState.viewportX      = s_viewportX;
    g_rfRenderState.viewportY      = s_viewportY;
    g_rfRenderState.viewportWidth  = s_viewportWidth;
    g_rfRenderState.viewportHeight = s_viewportHeight;
    g_rfRenderState.windowWidth    = windowWidth;
    g_rfRenderState.windowHeight   = windowHeight;
}

static void refreshWindowViewportFromWindow(void) {
    if (!s_window || !*s_window) return;

    int newW = 0;
    int newH = 0;
    s_window->getSizeInPixels(&newW, &newH);
    if (newW <= 0 || newH <= 0) {
        s_window->getSize(&newW, &newH);
    }
    if (newW <= 0 || newH <= 0) return;

    s_windowWidth = newW;
    s_windowHeight = newH;
    recalculateViewport(newW, newH);
}

static void snapshotFrameClearColor(RFGPUFrameData* frameData) {
    if (!frameData) return;

    float clearR = 0.0f;
    float clearG = 0.0f;
    float clearB = 0.0f;
    float clearA = 1.0f;
    if (s_getClearColor) {
        s_getClearColor(&clearR, &clearG, &clearB, &clearA);
    }
    setClearColor(frameData, clearR, clearG, clearB, clearA);
}

static u32 rfGLGetPersistentVertexPageCapacity(u32 size) {
    u32 capacity = RF_GL_PERSISTENT_VERTEX_PAGE_SIZE;
    while (capacity < size) {
        if (capacity > 0x80000000u) return 0;
        capacity <<= 1;
    }
    return capacity;
}

bool RFBackendGL::allocPersistentVertices(const void* data, u32 size,
                                            u64* outBufferHandle, u32* outOffset) {
    if (!data || size == 0 || !outBufferHandle || !outOffset) return false;

    RFGLPersistentVertexPage* targetPage = nullptr;
    u32 offset = 0;
    u32 pageIndex = 0;
    {
        std::lock_guard<std::mutex> lock(s_persistentVertexMutex);

        pageIndex = s_persistentVertexPageCount.load(std::memory_order_relaxed);
        if (pageIndex > 0) {
            RFGLPersistentVertexPage& page = s_persistentVertexPages[pageIndex - 1];
            if (page.writeOffset + size <= page.capacity)
                pageIndex--;
        }

        if (pageIndex == s_persistentVertexPageCount.load(std::memory_order_relaxed)) {
            if (pageIndex >= RF_GL_MAX_PERSISTENT_VERTEX_PAGES) return false;
            const u32 capacity = rfGLGetPersistentVertexPageCapacity(size);
            if (capacity < size) return false;
            RFGLPersistentVertexPage& page = s_persistentVertexPages[pageIndex];
            page = {};
            try {
                page.shadow.resize(capacity);
            } catch (const std::bad_alloc&) {
                page = {};
                return false;
            }
            page.capacity = capacity;
            s_persistentVertexPageCount.store(pageIndex + 1, std::memory_order_release);
        }

        RFGLPersistentVertexPage& page = s_persistentVertexPages[pageIndex];
        offset = page.writeOffset;
        page.writeOffset += size;
        targetPage = &page;

        *outBufferHandle = ((u64)s_persistentVertexGeneration.load(std::memory_order_relaxed) << 32) | ((u64)pageIndex + 1u);
        *outOffset = offset;
        memcpy(targetPage->shadow.data() + offset, data, size);
    }
    return true;
}

static void rfGLDeleteVertexPageObjects(RFGLPersistentVertexPage& page) {
    if (page.buffer) glDeleteBuffers(1, &page.buffer);
    if (page.vao) glDeleteVertexArrays(1, &page.vao);
    page = {};
}

static void rfGLDeleteRetiredVertexPagesLocked(bool all) {
    for (auto it = s_retiredVertexPages.begin(); it != s_retiredVertexPages.end();) {
        if (all || it->retiredFrame + RF_GL_RETIRED_VERTEX_PAGE_FRAMES < s_persistentVertexFrame) {
            rfGLDeleteVertexPageObjects(it->page);
            it = s_retiredVertexPages.erase(it);
        } else {
            ++it;
        }
    }
}

static void rfGLUploadVertexPage(RFGLPersistentVertexPage& page) {
    if (page.uploadedOffset >= page.writeOffset) return;

    if (!page.buffer) {
        glGenBuffers(1, &page.buffer);
        glBindBuffer(GL_ARRAY_BUFFER, page.buffer);
        glBufferData(GL_ARRAY_BUFFER, page.capacity, nullptr, GL_STATIC_DRAW);
        glGenVertexArrays(1, &page.vao);
        glBindVertexArray(page.vao);
        rfGLBackendSetupVertexAttribs();
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_indexBufferGL);
    } else {
        glBindBuffer(GL_ARRAY_BUFFER, page.buffer);
    }

    const u32 uploadOffset = page.uploadedOffset;
    const u32 uploadSize = page.writeOffset - uploadOffset;
    glBufferSubData(GL_ARRAY_BUFFER, (GLintptr)uploadOffset, (GLsizeiptr)uploadSize,
                    page.shadow.data() + uploadOffset);
    page.uploadedOffset = page.writeOffset;
}

static void rfGLFlushPersistentVertexUploads(void) {
    std::lock_guard<std::mutex> lock(s_persistentVertexMutex);

    for (RFGLRetiredVertexPage& retired : s_retiredVertexPages) {
        rfGLUploadVertexPage(retired.page);
    }

    const u32 pageCount = s_persistentVertexPageCount.load(std::memory_order_relaxed);
    for (u32 i = 0; i < pageCount; i++) {
        rfGLUploadVertexPage(s_persistentVertexPages[i]);
    }

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    s_persistentVertexFrame++;
    rfGLDeleteRetiredVertexPagesLocked(false);
}

static void rfGLDiscardPersistentVertexPages(void) {
    std::lock_guard<std::mutex> lock(s_persistentVertexMutex);

    s_retiredVertexPages.clear();

    const u32 pageCount = s_persistentVertexPageCount.load(std::memory_order_relaxed);
    for (u32 i = 0; i < pageCount; i++) {
        s_persistentVertexPages[i] = {};
    }
    s_persistentVertexPageCount.store(0, std::memory_order_release);
}

static void rfGLDestroyPersistentVertexPages(void) {
    std::lock_guard<std::mutex> lock(s_persistentVertexMutex);

    rfGLDeleteRetiredVertexPagesLocked(true);

    const u32 pageCount = s_persistentVertexPageCount.load(std::memory_order_relaxed);
    for (u32 i = 0; i < pageCount; i++) {
        RFGLPersistentVertexPage& page = s_persistentVertexPages[i];
        if (page.buffer) {
            glDeleteBuffers(1, &page.buffer);
        }
        if (page.vao) {
            glDeleteVertexArrays(1, &page.vao);
        }
        page = {};
    }
    s_persistentVertexPageCount.store(0, std::memory_order_release);
}

extern "C" void gl_resetPersistentVertices(void*) {
    std::lock_guard<std::mutex> lock(s_persistentVertexMutex);

    const u32 pageCount = s_persistentVertexPageCount.load(std::memory_order_relaxed);
    const u32 generation = s_persistentVertexGeneration.load(std::memory_order_relaxed);
    for (u32 i = 0; i < pageCount; i++) {
        RFGLPersistentVertexPage& page = s_persistentVertexPages[i];
        if (page.capacity != 0) {
            RFGLRetiredVertexPage retired;
            retired.page = std::move(page);
            retired.generation = generation;
            retired.index = i;
            retired.retiredFrame = s_persistentVertexFrame;
            try {
                s_retiredVertexPages.push_back(std::move(retired));
            } catch (const std::bad_alloc&) {
            }
        }
        page = {};
    }
    s_persistentVertexPageCount.store(0, std::memory_order_release);
    s_persistentVertexGeneration.store(generation + 1u, std::memory_order_release);
}

static const RFGLPersistentVertexPage* rfGLFindVertexPage(u64 vertexBufferHandle) {
    const u32 pageIndex = (u32)(vertexBufferHandle & 0xFFFFFFFFu) - 1u;
    const u32 generation = (u32)(vertexBufferHandle >> 32);
    if (generation == s_persistentVertexGeneration.load(std::memory_order_acquire)) {
        const u32 pageCount = s_persistentVertexPageCount.load(std::memory_order_acquire);
        if (pageIndex < pageCount) return &s_persistentVertexPages[pageIndex];
    }
    std::lock_guard<std::mutex> lock(s_persistentVertexMutex);
    for (const RFGLRetiredVertexPage& retired : s_retiredVertexPages) {
        if (retired.generation == generation && retired.index == pageIndex) return &retired.page;
    }
    if (generation == s_persistentVertexGeneration.load(std::memory_order_relaxed) &&
        pageIndex < s_persistentVertexPageCount.load(std::memory_order_relaxed)) {
        return &s_persistentVertexPages[pageIndex];
    }
    return nullptr;
}

extern "C" unsigned int rfGLResolveVertexArrayHandle(u64 vertexBufferHandle) {
    if (vertexBufferHandle == 0) return s_vao;
    const RFGLPersistentVertexPage* page = rfGLFindVertexPage(vertexBufferHandle);
    return page ? page->vao : 0;
}

extern "C" unsigned int rfGLResolveVertexBufferHandle(u64 vertexBufferHandle) {
    if (vertexBufferHandle == 0) return s_vertexBuffer;
    const RFGLPersistentVertexPage* page = rfGLFindVertexPage(vertexBufferHandle);
    return page ? page->buffer : 0;
}

extern "C" bool rfGLAcquireContext(void) {
    if (!s_window || !*s_window || !s_glctx) return false;
    if (s_glContextLockDepth++ == 0) {
        s_glContextMutex.lock();
        if (!s_window->makeGLCurrent(s_glctx)) {
            RF_ERROR("gl", "SDL_GL_MakeCurrent failed");
            s_glContextMutex.unlock();
            s_glContextLockDepth = 0;
            return false;
        }
    }
    return true;
}

extern "C" bool rfGLTryAcquireContext(void) {
    if (!s_window || !s_glctx) return false;
    if (s_glContextLockDepth > 0) {
        s_glContextLockDepth++;
        return true;
    }
    if (!s_glContextMutex.try_lock()) {
        return false;
    }
    if (!s_window->makeGLCurrent(s_glctx)) {
        RF_ERROR("gl", "SDL_GL_MakeCurrent failed");
        s_glContextMutex.unlock();
        return false;
    }
    s_glContextLockDepth = 1;
    return true;
}

extern "C" void rfGLReleaseContext(void) {
    if (s_glContextLockDepth <= 0) return;
    if (--s_glContextLockDepth == 0) {
        s_window->releaseGLCurrent();
        s_glContextMutex.unlock();
    }
}

extern "C" bool rfGLIsContextHeld(void) {
    return s_glContextLockDepth > 0;
}

static GLuint compileStage(GLenum type, const char* src) {
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(sh, sizeof(log), nullptr, log);
        RF_ERROR("gl", "shader error:\n%s", log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

static GLuint linkSimple(GLuint vs, GLuint fs) {
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
        RF_ERROR("gl", "link error:\n%s", log);
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

static void createDepthToIA8Pipeline(void) {
    rainfall::shader::RFShaderGenDepthToIA8Target target;
    target.language = RF_SHADER_LANG_GLSL;
    target.explicitBindings = false;
    target.flipDepth = rfGLReversedDepthActive();

    std::string vsSrc = std::string(RF_GL_GLSL_VERSION) +
                        rainfall::shader::rfShaderGenDepthToIA8Vertex(target);
    std::string fsSrc = std::string(RF_GL_GLSL_VERSION) +
                        rainfall::shader::rfShaderGenDepthToIA8Fragment(target);

    GLuint vs = compileStage(GL_VERTEX_SHADER,   vsSrc.c_str());
    GLuint fs = compileStage(GL_FRAGMENT_SHADER, fsSrc.c_str());
    if (!vs || !fs) { glDeleteShader(vs); glDeleteShader(fs); return; }

    s_depthToIA8Program = linkSimple(vs, fs);
    glDeleteShader(vs);
    glDeleteShader(fs);
    if (!s_depthToIA8Program) return;

    s_depthToIA8_uDepthTex = glGetUniformLocation(s_depthToIA8Program, "uDepthTex");
    s_depthToIA8_uSrcRect  = glGetUniformLocation(s_depthToIA8Program, "uSrcRect");
    s_depthToIA8_uDstSize  = glGetUniformLocation(s_depthToIA8Program, "uDstSize");

    glGenVertexArrays(1, &s_depthToIA8Vao);
}

static void createOffscreenTargets(void) {
    glGenTextures(1, &s_offscreenColorTex);
    glBindTexture(GL_TEXTURE_2D, s_offscreenColorTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8,
                 s_renderWidth, s_renderHeight, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenTextures(1, &s_offscreenDepthTex);
    glBindTexture(GL_TEXTURE_2D, s_offscreenDepthTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F,
                 s_renderWidth, s_renderHeight, 0,
                 GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
    glBindTexture(GL_TEXTURE_2D, 0);

    glGenFramebuffers(1, &s_offscreenFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, s_offscreenFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                           GL_TEXTURE_2D, s_offscreenColorTex, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                           GL_TEXTURE_2D, s_offscreenDepthTex, 0);
    {
        const GLenum drawBufs[] = { GL_COLOR_ATTACHMENT0 };
        glDrawBuffers(1, drawBufs);
    }
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE)
        RF_ERROR("gl", "offscreen FBO incomplete: 0x%X", status);

    glGenTextures(1, &s_resolveColorTex);
    glBindTexture(GL_TEXTURE_2D, s_resolveColorTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8,
                 s_renderWidth, s_renderHeight, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenTextures(1, &s_resolveDepthTex);
    glBindTexture(GL_TEXTURE_2D, s_resolveDepthTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F,
                 s_renderWidth, s_renderHeight, 0,
                 GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
    glBindTexture(GL_TEXTURE_2D, 0);

    glGenFramebuffers(1, &s_resolveFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, s_resolveFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                           GL_TEXTURE_2D, s_resolveColorTex, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                           GL_TEXTURE_2D, s_resolveDepthTex, 0);
    {
        const GLenum drawBufs[] = { GL_COLOR_ATTACHMENT0 };
        glDrawBuffers(1, drawBufs);
    }
    status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE)
        RF_ERROR("gl", "resolve FBO incomplete: 0x%X", status);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    glGenFramebuffers(1, &s_efbCopyFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, s_efbCopyFbo);
    {
        const GLenum drawBufs[] = { GL_COLOR_ATTACHMENT0 };
        glDrawBuffers(1, drawBufs);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    glGenTextures(1, &s_sceneDepthSnapshotTex);
    glBindTexture(GL_TEXTURE_2D, s_sceneDepthSnapshotTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F,
                 s_renderWidth, s_renderHeight, 0,
                 GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
    glBindTexture(GL_TEXTURE_2D, 0);

    glGenFramebuffers(1, &s_sceneDepthSnapshotFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, s_sceneDepthSnapshotFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                           GL_TEXTURE_2D, s_sceneDepthSnapshotTex, 0);
    {
        const GLenum drawBufs[] = { GL_NONE };
        glDrawBuffers(1, drawBufs);
        glReadBuffer(GL_NONE);
    }
    status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        RF_ERROR("gl", "scene depth snapshot FBO incomplete: 0x%X", status);
        glDeleteFramebuffers(1, &s_sceneDepthSnapshotFbo);
        s_sceneDepthSnapshotFbo = 0;
    }
    s_sceneDepthSnapshotValid = false;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

#if RF_POST_PROCESSING
    rfPostProcessGLInit();
#endif
}

static void deleteOffscreenTargets(void) {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glUseProgram(0);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    rfGLDestroyPokeZ();
    if (s_depthToIA8Program) { glDeleteProgram(s_depthToIA8Program);      s_depthToIA8Program = 0; }
    if (s_depthToIA8Vao)     { glDeleteVertexArrays(1, &s_depthToIA8Vao); s_depthToIA8Vao     = 0; }

    if (s_resolveColorTex)   { glDeleteTextures(1,     &s_resolveColorTex);   s_resolveColorTex   = 0; }
    if (s_resolveDepthTex)   { glDeleteTextures(1,     &s_resolveDepthTex);   s_resolveDepthTex   = 0; }
    if (s_resolveFbo)        { glDeleteFramebuffers(1, &s_resolveFbo);        s_resolveFbo        = 0; }

    if (s_offscreenColorTex) { glDeleteTextures(1,     &s_offscreenColorTex); s_offscreenColorTex = 0; }
    if (s_offscreenDepthTex) { glDeleteTextures(1,     &s_offscreenDepthTex); s_offscreenDepthTex = 0; }
    if (s_offscreenFbo)      { glDeleteFramebuffers(1, &s_offscreenFbo);      s_offscreenFbo      = 0; }
    if (s_efbCopyFbo)        { glDeleteFramebuffers(1, &s_efbCopyFbo);        s_efbCopyFbo        = 0; }

    s_sceneDepthSnapshotValid = false;
    if (s_sceneDepthSnapshotFbo) { glDeleteFramebuffers(1, &s_sceneDepthSnapshotFbo); s_sceneDepthSnapshotFbo = 0; }
    if (s_sceneDepthSnapshotTex) { glDeleteTextures(1,     &s_sceneDepthSnapshotTex); s_sceneDepthSnapshotTex = 0; }
    if (s_efbSavedColorFbo)      { glDeleteFramebuffers(1, &s_efbSavedColorFbo);      s_efbSavedColorFbo      = 0; }
    if (s_efbSavedColorRbo)      { glDeleteRenderbuffers(1, &s_efbSavedColorRbo);     s_efbSavedColorRbo      = 0; }
#if RF_POST_PROCESSING
    rfPostProcessGLShutdown();
#endif
    rfEfbBloomBlurGLShutdown();
}

static void uploadFrameVertices(const RFGPUFrameData* frame) {
    if (!frame || (frame->cpuWriteOffset == 0 && frame->indexWriteOffset == 0) || !s_vertexBuffers[0]) return;
    u32 uploadSize = frame->cpuWriteOffset;
    if (uploadSize > RF_GPU_RING_BUFFER_SIZE) uploadSize = RF_GPU_RING_BUFFER_SIZE;
    s_vertexBufferIdx = (s_vertexBufferIdx + 1) & 3;
    s_vertexBuffer = s_vertexBuffers[s_vertexBufferIdx];
    s_vao = s_vaos[s_vertexBufferIdx];
    rfGLWaitAndClearVertexBufferFence(&s_vertexBufferFences[s_vertexBufferIdx]);
    glBindBuffer(GL_ARRAY_BUFFER, s_vertexBuffer);
    if (uploadSize > 0) {
        void* mapped = glMapBufferRange(GL_ARRAY_BUFFER, 0, uploadSize,
                                        GL_MAP_WRITE_BIT |
                                        GL_MAP_INVALIDATE_BUFFER_BIT |
                                        GL_MAP_UNSYNCHRONIZED_BIT);
        if (mapped) {
            memcpy(mapped, frame->cpuBuffer, uploadSize);
            glUnmapBuffer(GL_ARRAY_BUFFER);
        } else {
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)uploadSize, frame->cpuBuffer, GL_STREAM_DRAW);
        }
    }

    if (frame->indexWriteOffset > 0 && s_indexBufferGL) {
        glBindVertexArray(s_vao);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)frame->indexWriteOffset,
                     frame->cpuIndexBuffer, GL_STREAM_DRAW);
        glBindVertexArray(0);
    }
}

struct RFGLTexCopyState {
    u16 srcLeft, srcTop, srcWd, srcHt;
    u16 dstWd, dstHt;
    GXTexFmt dstFmt;
};

static RFGLTexCopyState s_cmdTexCopyState = {};
static GXPaletteEntry* s_sharedPalettes = g_palettes;

struct RFGLReplayState {
    RFGXState gxState;
    GXPaletteEntry palettes[GX_MAX_PALETTES];
    GXBool nativeEndianArrays;
};

static RFGLReplayState s_renderReplayState = {};

struct RFGLCmdReader {
    const u8* data;
    u32 size;
    u32 offset;
};

static inline void rfGLCmdReadBytes(RFGLCmdReader* reader, void* out, u32 size) {
    memcpy(out, reader->data + reader->offset, size);
    reader->offset += size;
}

static inline u8 rfGLCmdReadU8(RFGLCmdReader* reader) {
    return reader->data[reader->offset++];
}

static inline u16 rfGLCmdReadU16(RFGLCmdReader* reader) {
    u16 value;
    rfGLCmdReadBytes(reader, &value, sizeof(value));
    return value;
}

static inline u32 rfGLCmdReadU32(RFGLCmdReader* reader) {
    u32 value;
    rfGLCmdReadBytes(reader, &value, sizeof(value));
    return value;
}

static inline s8 rfGLCmdReadS8(RFGLCmdReader* reader) {
    s8 value;
    rfGLCmdReadBytes(reader, &value, sizeof(value));
    return value;
}

static inline f32 rfGLCmdReadF32(RFGLCmdReader* reader) {
    f32 value;
    rfGLCmdReadBytes(reader, &value, sizeof(value));
    return value;
}

static void rfGLReplayDisplayListToReplayState(const void* list, u32 nbytes) {
    rfGXReplayDisplayListStateOnlyEx(&s_renderReplayState.gxState,
                                     s_renderReplayState.nativeEndianArrays,
                                     list, nbytes);
}

#define g_gxState s_renderReplayState.gxState
#define g_palettes s_renderReplayState.palettes
#define s_nativeEndianArrays s_renderReplayState.nativeEndianArrays

static void rfGLDecodeRenderCommands(const RFGPUFrameData* frame) {
    if (!frame || !frame->renderCommandBuffer) return;

    RFGLCmdReader reader = {
        frame->renderCommandBuffer,
        frame->renderCommandWriteOffset,
        0
    };

    while (reader.offset < reader.size) {
        switch ((RFGPURenderCommandOpcode)rfGLCmdReadU8(&reader)) {
            case RF_GPU_CMD_GX_SET_ZMODE:
                g_gxState.zMode.enable = (GXBool)rfGLCmdReadU8(&reader);
                g_gxState.zMode.func = (GXCompare)rfGLCmdReadU8(&reader);
                g_gxState.zMode.updateEnable = (GXBool)rfGLCmdReadU8(&reader);
                setDirty(&g_gxState, RF_DIRTY_ZMODE);
                break;

            case RF_GPU_CMD_GX_SET_ZCOMPLOC:
                g_gxState.zCompLoc = (GXBool)rfGLCmdReadU8(&reader);
                setDirty(&g_gxState, RF_DIRTY_ZTEX);
                break;

            case RF_GPU_CMD_GX_SET_ZTEXTURE:
                g_gxState.zTexture.op = (GXZTexOp)rfGLCmdReadU8(&reader);
                g_gxState.zTexture.fmt = (GXTexFmt)rfGLCmdReadU8(&reader);
                g_gxState.zTexture.bias = rfGLCmdReadU32(&reader);
                setDirty(&g_gxState, RF_DIRTY_ZTEX);
                break;

            case RF_GPU_CMD_GX_SET_BLEND_MODE:
                g_gxState.blend.mode = (GXBlendMode)rfGLCmdReadU8(&reader);
                g_gxState.blend.srcFactor = (GXBlendFactor)rfGLCmdReadU8(&reader);
                g_gxState.blend.dstFactor = (GXBlendFactor)rfGLCmdReadU8(&reader);
                g_gxState.blend.logicOp = (GXLogicOp)rfGLCmdReadU8(&reader);
                setDirty(&g_gxState, RF_DIRTY_BLEND);
                break;

            case RF_GPU_CMD_GX_SET_COLOR_UPDATE:
                g_gxState.colorUpdate = (GXBool)rfGLCmdReadU8(&reader);
                setDirty(&g_gxState, RF_DIRTY_BLEND);
                break;

            case RF_GPU_CMD_GX_SET_ALPHA_UPDATE:
                g_gxState.alphaUpdate = (GXBool)rfGLCmdReadU8(&reader);
                setDirty(&g_gxState, RF_DIRTY_BLEND);
                break;

            case RF_GPU_CMD_GX_SET_DST_ALPHA:
                g_gxState.dstAlphaEnabled = (GXBool)rfGLCmdReadU8(&reader);
                g_gxState.dstAlpha = rfGLCmdReadU8(&reader);
                setDirty(&g_gxState, RF_DIRTY_TEV | RF_DIRTY_BLEND);
                break;

            case RF_GPU_CMD_GX_SET_CULL_MODE:
                g_gxState.cullMode = (GXCullMode)rfGLCmdReadU8(&reader);
                setDirty(&g_gxState, RF_DIRTY_CULL);
                break;

            case RF_GPU_CMD_GX_SET_TEX_COPY_SRC:
                s_cmdTexCopyState.srcLeft = rfGLCmdReadU16(&reader);
                s_cmdTexCopyState.srcTop = rfGLCmdReadU16(&reader);
                s_cmdTexCopyState.srcWd = rfGLCmdReadU16(&reader);
                s_cmdTexCopyState.srcHt = rfGLCmdReadU16(&reader);
                break;

            case RF_GPU_CMD_GX_SET_TEX_COPY_DST:
                s_cmdTexCopyState.dstWd = rfGLCmdReadU16(&reader);
                s_cmdTexCopyState.dstHt = rfGLCmdReadU16(&reader);
                s_cmdTexCopyState.dstFmt = (GXTexFmt)rfGLCmdReadU8(&reader);
                break;

            case RF_GPU_CMD_GX_SET_COPY_CLEAR:
                rfGLCmdReadBytes(&reader, &g_gxState.clearColor, sizeof(g_gxState.clearColor));
                g_gxState.clearZ = rfGLCmdReadU32(&reader);
                break;

            case RF_GPU_CMD_GX_SET_VTX_DESC: {
                GXAttr attr = (GXAttr)rfGLCmdReadU8(&reader);
                GXAttrType type = (GXAttrType)rfGLCmdReadU8(&reader);
                if (attr < GX_VA_MAX_ATTR) {
                    g_gxState.vtxDesc[attr] = type;
                    setDirty(&g_gxState, RF_DIRTY_VERTEX);
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_VTX_DESCV: {
                u8 count = rfGLCmdReadU8(&reader);
                for (u8 i = 0; i < count; i++) {
                    GXAttr attr = (GXAttr)rfGLCmdReadU8(&reader);
                    GXAttrType type = (GXAttrType)rfGLCmdReadU8(&reader);
                    if (attr < GX_VA_MAX_ATTR) g_gxState.vtxDesc[attr] = type;
                }
                setDirty(&g_gxState, RF_DIRTY_VERTEX);
                break;
            }

            case RF_GPU_CMD_GX_CLEAR_VTX_DESC:
                for (int i = 0; i < GX_VA_MAX_ATTR; i++) g_gxState.vtxDesc[i] = GX_NONE;
                setDirty(&g_gxState, RF_DIRTY_VERTEX);
                break;

            case RF_GPU_CMD_GX_SET_VTX_ATTR_FMT: {
                GXVtxFmt vtxfmt = (GXVtxFmt)rfGLCmdReadU8(&reader);
                GXAttr attr = (GXAttr)rfGLCmdReadU8(&reader);
                GXCompCnt cnt = (GXCompCnt)rfGLCmdReadU8(&reader);
                GXCompType type = (GXCompType)rfGLCmdReadU8(&reader);
                u8 frac = rfGLCmdReadU8(&reader);
                if (vtxfmt < GX_MAX_VTXFMT && attr < GX_VA_MAX_ATTR) {
                    g_gxState.vtxFmts[vtxfmt].attrs[attr].cnt = cnt;
                    g_gxState.vtxFmts[vtxfmt].attrs[attr].type = type;
                    g_gxState.vtxFmts[vtxfmt].attrs[attr].frac = frac;
                    setDirty(&g_gxState, RF_DIRTY_VERTEX);
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_VTX_ATTR_FMTV: {
                GXVtxFmt vtxfmt = (GXVtxFmt)rfGLCmdReadU8(&reader);
                u8 count = rfGLCmdReadU8(&reader);
                for (u8 i = 0; i < count; i++) {
                    GXAttr attr = (GXAttr)rfGLCmdReadU8(&reader);
                    GXCompCnt cnt = (GXCompCnt)rfGLCmdReadU8(&reader);
                    GXCompType type = (GXCompType)rfGLCmdReadU8(&reader);
                    u8 frac = rfGLCmdReadU8(&reader);
                    if (vtxfmt < GX_MAX_VTXFMT && attr < GX_VA_MAX_ATTR) {
                        g_gxState.vtxFmts[vtxfmt].attrs[attr].cnt = cnt;
                        g_gxState.vtxFmts[vtxfmt].attrs[attr].type = type;
                        g_gxState.vtxFmts[vtxfmt].attrs[attr].frac = frac;
                    }
                }
                setDirty(&g_gxState, RF_DIRTY_VERTEX);
                break;
            }

            case RF_GPU_CMD_GX_SET_ARRAY: {
                GXAttr attr = (GXAttr)rfGLCmdReadU8(&reader);
                const void* dataPtr = NULL;
                rfGLCmdReadBytes(&reader, &dataPtr, sizeof(dataPtr));
                u8 stride = rfGLCmdReadU8(&reader);
                if (attr < GX_VA_MAX_ATTR) {
                    g_gxState.vtxArrays[attr].data = dataPtr;
                    g_gxState.vtxArrays[attr].stride = stride;
                    setDirty(&g_gxState, RF_DIRTY_VERTEX);
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_ARRAY_NATIVE_ENDIAN:
                s_nativeEndianArrays = (GXBool)rfGLCmdReadU8(&reader);
                break;

            case RF_GPU_CMD_GX_SET_TEX_COORD_GEN2: {
                GXTexCoordID dst = (GXTexCoordID)rfGLCmdReadU8(&reader);
                GXTexGenType func = (GXTexGenType)rfGLCmdReadU8(&reader);
                GXTexGenSrc src = (GXTexGenSrc)rfGLCmdReadU8(&reader);
                u32 mtx = rfGLCmdReadU32(&reader);
                GXBool normalize = (GXBool)rfGLCmdReadU8(&reader);
                u32 pt = rfGLCmdReadU32(&reader);
                if (dst >= GX_TEXCOORD0 && dst <= GX_TEXCOORD7) {
                    u32 idx = dst - GX_TEXCOORD0;
                    g_gxState.texCoordGens[idx].type = func;
                    g_gxState.texCoordGens[idx].src = src;
                    g_gxState.texCoordGens[idx].mtx = (GXTexMtx)mtx;
                    g_gxState.texCoordGens[idx].postMtx = (GXPTTexMtx)pt;
                    g_gxState.texCoordGens[idx].normalize = normalize;
                    setDirty(&g_gxState, RF_DIRTY_TEXGEN);
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_NUM_TEX_GENS:
                g_gxState.numTexGens = rfGLCmdReadU8(&reader);
                for (int i = 0; i < 8; i++) g_gxState.texCoordGens[i].type = GX_TG_MTX2x4;
                setDirty(&g_gxState, RF_DIRTY_TEXGEN);
                break;

            case RF_GPU_CMD_GX_SET_PROJECTION:
                g_gxState.projType = (GXProjectionType)rfGLCmdReadU8(&reader);
                rfGLCmdReadBytes(&reader, g_gxState.projection, sizeof(RFMtx44));
                setDirty(&g_gxState, RF_DIRTY_MATRIX);
                break;

            case RF_GPU_CMD_GX_LOAD_POS_MTX_IMM: {
                u32 id = rfGLCmdReadU32(&reader);
                u32 idx = id / 3;
                if (idx < RF_MAX_PNMTX) {
                    rfGLCmdReadBytes(&reader, g_gxState.pnMtx[idx].pos, sizeof(RFMtx34));
                    setDirty(&g_gxState, RF_DIRTY_POSMTX);
                } else {
                    reader.offset += sizeof(RFMtx34);
                }
                break;
            }

            case RF_GPU_CMD_GX_LOAD_NRM_MTX_IMM: {
                u32 id = rfGLCmdReadU32(&reader);
                u32 idx = id / 3;
                if (idx < RF_MAX_PNMTX) {
                    f32 tmp[3][4];
                    rfGLCmdReadBytes(&reader, tmp, sizeof(RFMtx34));
                    for (u32 r = 0; r < 3; r++) {
                        for (u32 c = 0; c < 3; c++) g_gxState.pnMtx[idx].nrm[r][c] = tmp[r][c];
                        g_gxState.pnMtx[idx].nrm[r][3] = 0.0f;
                    }
                    setDirty(&g_gxState, RF_DIRTY_POSMTX);
                } else {
                    reader.offset += sizeof(RFMtx34);
                }
                break;
            }

            case RF_GPU_CMD_GX_LOAD_NRM_MTX_IMM_3X3: {
                u32 id = rfGLCmdReadU32(&reader);
                f32 mtx[3][3];
                rfGLCmdReadBytes(&reader, mtx, sizeof(mtx));
                u32 idx = id / 3;
                if (idx < RF_MAX_PNMTX) {
                    for (int i = 0; i < 3; i++) {
                        for (int j = 0; j < 3; j++) g_gxState.pnMtx[idx].nrm[i][j] = mtx[i][j];
                        g_gxState.pnMtx[idx].nrm[i][3] = 0.0f;
                    }
                    setDirty(&g_gxState, RF_DIRTY_POSMTX);
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_CURRENT_MTX: {
                u32 id = rfGLCmdReadU32(&reader);
                u32 idx = id / 3;
                if (idx < RF_MAX_PNMTX) {
                    g_gxState.currentPnMtx = idx;
                    setDirty(&g_gxState, RF_DIRTY_POSMTX);
                }
                break;
            }

            case RF_GPU_CMD_GX_LOAD_TEX_MTX_IMM: {
                u32 id = rfGLCmdReadU32(&reader);
                GXTexMtxType type = (GXTexMtxType)rfGLCmdReadU8(&reader);
                f32 temp34[3][4] = {};
                if (type == GX_MTX3x4) {
                    rfGLCmdReadBytes(&reader, temp34, sizeof(temp34));
                } else {
                    f32 temp24[2][4];
                    rfGLCmdReadBytes(&reader, temp24, sizeof(temp24));
                    for (int i = 0; i < 2; i++)
                        for (int j = 0; j < 4; j++)
                            temp34[i][j] = temp24[i][j];
                    for (int j = 0; j < 4; j++)
                        temp34[2][j] = (j == 2) ? 1.0f : 0.0f;
                }

                if (id >= GX_PTTEXMTX0) {
                    u32 ptIdx = (id - GX_PTTEXMTX0) / 3;
                    if (ptIdx < RF_MAX_PTTEXMTX) {
                        memcpy(g_gxState.ptTexMtx[ptIdx], temp34, sizeof(temp34));
                        g_gxState.ptTexMtxValid[ptIdx] = GX_TRUE;
                        setDirty(&g_gxState, RF_DIRTY_MATRIX);
                    }
                } else {
                    u32 slotIdx = (id >= 30) ? (id - 30) / 3 : id;
                    if (slotIdx < RF_MAX_TEXMTX) {
                        memcpy(g_gxState.texMtx[slotIdx], temp34, sizeof(temp34));
                        g_gxState.texMtxValid[slotIdx] = GX_TRUE;
                        setDirty(&g_gxState, RF_DIRTY_MATRIX);
                    }
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_VIEWPORT:
                g_gxState.vpLeft = rfGLCmdReadF32(&reader);
                g_gxState.vpTop = rfGLCmdReadF32(&reader);
                g_gxState.vpWidth = rfGLCmdReadF32(&reader);
                g_gxState.vpHeight = rfGLCmdReadF32(&reader);
                g_gxState.vpNearZ = rfGLCmdReadF32(&reader);
                g_gxState.vpFarZ = rfGLCmdReadF32(&reader);
                setDirty(&g_gxState, RF_DIRTY_VIEWPORT);
                break;

            case RF_GPU_CMD_GX_SET_SCISSOR:
                g_gxState.scissorLeft = rfGLCmdReadU32(&reader);
                g_gxState.scissorTop = rfGLCmdReadU32(&reader);
                g_gxState.scissorWidth = rfGLCmdReadU32(&reader);
                g_gxState.scissorHeight = rfGLCmdReadU32(&reader);
                setDirty(&g_gxState, RF_DIRTY_VIEWPORT);
                break;

            case RF_GPU_CMD_GX_SET_CLIP_MODE:
                g_gxState.clipMode = (GXClipMode)rfGLCmdReadU8(&reader);
                setDirty(&g_gxState, RF_DIRTY_BLEND);
                break;

            case RF_GPU_CMD_GX_SET_NUM_CHANS:
                g_gxState.numChans = rfGLCmdReadU8(&reader);
                setDirty(&g_gxState, RF_DIRTY_LIGHTING);
                break;

            case RF_GPU_CMD_GX_SET_CHAN_CTRL: {
                GXChannelID chan = (GXChannelID)rfGLCmdReadU8(&reader);
                GXBool enable = (GXBool)rfGLCmdReadU8(&reader);
                GXColorSrc amb = (GXColorSrc)rfGLCmdReadU8(&reader);
                GXColorSrc mat = (GXColorSrc)rfGLCmdReadU8(&reader);
                u32 lightMask = rfGLCmdReadU32(&reader);
                GXDiffuseFn diff = (GXDiffuseFn)rfGLCmdReadU8(&reader);
                GXAttnFn attn = (GXAttnFn)rfGLCmdReadU8(&reader);
                int idx = -1;
                switch (chan) {
                    case GX_COLOR0: idx = 0; break;
                    case GX_ALPHA0: idx = 1; break;
                    case GX_COLOR1: idx = 2; break;
                    case GX_ALPHA1: idx = 3; break;
                    default: break;
                }
                if (idx >= 0) {
                    g_gxState.channelConfig[idx].lightingEnabled = enable ? GX_TRUE : GX_FALSE;
                    g_gxState.channelConfig[idx].ambSrc = amb;
                    g_gxState.channelConfig[idx].matSrc = mat;
                    g_gxState.channelConfig[idx].lightMask = lightMask;
                    g_gxState.channelConfig[idx].diffFn = diff;
                    g_gxState.channelConfig[idx].attnFn = attn;
                    setDirty(&g_gxState, RF_DIRTY_LIGHTING);
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_CHAN_AMB_COLOR: {
                GXChannelID chan = (GXChannelID)rfGLCmdReadU8(&reader);
                GXColor color;
                rfGLCmdReadBytes(&reader, &color, sizeof(color));
                int idx = -1;
                switch (chan) {
                    case GX_COLOR0: idx = 0; break;
                    case GX_ALPHA0: idx = 1; break;
                    case GX_COLOR1: idx = 2; break;
                    case GX_ALPHA1: idx = 3; break;
                    default: break;
                }
                if (idx >= 0) {
                    g_gxState.chanAmbColor[idx] = color;
                    setDirty(&g_gxState, RF_DIRTY_LIGHTING);
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_CHAN_MAT_COLOR: {
                GXChannelID chan = (GXChannelID)rfGLCmdReadU8(&reader);
                GXColor color;
                rfGLCmdReadBytes(&reader, &color, sizeof(color));
                int idx = -1;
                switch (chan) {
                    case GX_COLOR0: idx = 0; break;
                    case GX_ALPHA0: idx = 1; break;
                    case GX_COLOR1: idx = 2; break;
                    case GX_ALPHA1: idx = 3; break;
                    default: break;
                }
                if (idx >= 0) {
                    g_gxState.chanMatColor[idx] = color;
                    setDirty(&g_gxState, RF_DIRTY_LIGHTING);
                }
                break;
            }

            case RF_GPU_CMD_GX_LOAD_LIGHT_OBJ_IMM: {
                GXLightID light = (GXLightID)rfGLCmdReadU8(&reader);
                u32 idx = 0;
                u32 id = (u32)light;
                while (id > 1) { id >>= 1; idx++; }
                RFLightState lightState = {};
                lightState.posX = rfGLCmdReadF32(&reader);
                lightState.posY = rfGLCmdReadF32(&reader);
                lightState.posZ = rfGLCmdReadF32(&reader);
                lightState.dirX = rfGLCmdReadF32(&reader);
                lightState.dirY = rfGLCmdReadF32(&reader);
                lightState.dirZ = rfGLCmdReadF32(&reader);
                GXColor color;
                rfGLCmdReadBytes(&reader, &color, sizeof(color));
                lightState.color.r = color.r * (1.0f / 255.0f);
                lightState.color.g = color.g * (1.0f / 255.0f);
                lightState.color.b = color.b * (1.0f / 255.0f);
                lightState.color.a = color.a * (1.0f / 255.0f);
                lightState.a0 = rfGLCmdReadF32(&reader);
                lightState.a1 = rfGLCmdReadF32(&reader);
                lightState.a2 = rfGLCmdReadF32(&reader);
                lightState.k0 = rfGLCmdReadF32(&reader);
                lightState.k1 = rfGLCmdReadF32(&reader);
                lightState.k2 = rfGLCmdReadF32(&reader);
                if (idx < RF_MAX_LIGHTS) {
                    g_gxState.lights[idx] = lightState;
                    setDirty(&g_gxState, RF_DIRTY_LIGHTING);
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_FOG: {
                GXColor color;
                g_gxState.fog.type = (GXFogType)rfGLCmdReadU8(&reader);
                g_gxState.fog.startZ = rfGLCmdReadF32(&reader);
                g_gxState.fog.endZ = rfGLCmdReadF32(&reader);
                g_gxState.fog.nearZ = rfGLCmdReadF32(&reader);
                g_gxState.fog.farZ = rfGLCmdReadF32(&reader);
                rfGLCmdReadBytes(&reader, &color, sizeof(color));
                g_gxState.fog.color.r = color.r * (1.0f / 255.0f);
                g_gxState.fog.color.g = color.g * (1.0f / 255.0f);
                g_gxState.fog.color.b = color.b * (1.0f / 255.0f);
                g_gxState.fog.color.a = color.a * (1.0f / 255.0f);
                {
                    f32 coef[3];
                    rainfall::render::fog::computeCoefs(
                        (u8)g_gxState.fog.type, g_gxState.fog.startZ, g_gxState.fog.endZ,
                        g_gxState.fog.nearZ, g_gxState.fog.farZ, coef);
                    rfDLSetFogCoefs(coef[0], coef[1], coef[2]);
                }
                setDirty(&g_gxState, RF_DIRTY_FOG);
                break;
            }

            case RF_GPU_CMD_GX_SET_FOG_COLOR: {
                GXColor color;
                rfGLCmdReadBytes(&reader, &color, sizeof(color));
                g_gxState.fog.color.r = color.r * (1.0f / 255.0f);
                g_gxState.fog.color.g = color.g * (1.0f / 255.0f);
                g_gxState.fog.color.b = color.b * (1.0f / 255.0f);
                g_gxState.fog.color.a = color.a * (1.0f / 255.0f);
                setDirty(&g_gxState, RF_DIRTY_FOG);
                break;
            }

            case RF_GPU_CMD_GX_SET_FOG_RANGE_ADJ: {
                g_gxState.fog.rangeAdjEnable = rfGLCmdReadU8(&reader);
                g_gxState.fog.rangeAdjCenter = rfGLCmdReadU16(&reader);
                rfGLCmdReadBytes(&reader, g_gxState.fog.rangeAdjTable, sizeof(g_gxState.fog.rangeAdjTable));
                setDirty(&g_gxState, RF_DIRTY_FOG);
                break;
            }

            case RF_GPU_CMD_GX_SET_TEV_COLOR_IN: {
                GXTevStageID stage = (GXTevStageID)rfGLCmdReadU8(&reader);
                if (stage < GX_MAX_TEVSTAGE) {
                    g_gxState.tevStages[stage].colorIn.a = (GXTevColorArg)rfGLCmdReadU8(&reader);
                    g_gxState.tevStages[stage].colorIn.b = (GXTevColorArg)rfGLCmdReadU8(&reader);
                    g_gxState.tevStages[stage].colorIn.c = (GXTevColorArg)rfGLCmdReadU8(&reader);
                    g_gxState.tevStages[stage].colorIn.d = (GXTevColorArg)rfGLCmdReadU8(&reader);
                    setDirty(&g_gxState, RF_DIRTY_TEV);
                } else {
                    reader.offset += 4;
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_TEV_ALPHA_IN: {
                GXTevStageID stage = (GXTevStageID)rfGLCmdReadU8(&reader);
                if (stage < GX_MAX_TEVSTAGE) {
                    g_gxState.tevStages[stage].alphaIn.a = (GXTevAlphaArg)rfGLCmdReadU8(&reader);
                    g_gxState.tevStages[stage].alphaIn.b = (GXTevAlphaArg)rfGLCmdReadU8(&reader);
                    g_gxState.tevStages[stage].alphaIn.c = (GXTevAlphaArg)rfGLCmdReadU8(&reader);
                    g_gxState.tevStages[stage].alphaIn.d = (GXTevAlphaArg)rfGLCmdReadU8(&reader);
                    setDirty(&g_gxState, RF_DIRTY_TEV);
                } else {
                    reader.offset += 4;
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_TEV_COLOR_OP: {
                GXTevStageID stage = (GXTevStageID)rfGLCmdReadU8(&reader);
                if (stage < GX_MAX_TEVSTAGE) {
                    g_gxState.tevStages[stage].colorOp.op = (GXTevOp)rfGLCmdReadU8(&reader);
                    g_gxState.tevStages[stage].colorOp.bias = (GXTevBias)rfGLCmdReadU8(&reader);
                    g_gxState.tevStages[stage].colorOp.scale = (GXTevScale)rfGLCmdReadU8(&reader);
                    g_gxState.tevStages[stage].colorOp.clamp = (GXBool)rfGLCmdReadU8(&reader);
                    g_gxState.tevStages[stage].colorOp.outReg = (GXTevRegID)rfGLCmdReadU8(&reader);
                    setDirty(&g_gxState, RF_DIRTY_TEV);
                } else {
                    reader.offset += 5;
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_TEV_ALPHA_OP: {
                GXTevStageID stage = (GXTevStageID)rfGLCmdReadU8(&reader);
                if (stage < GX_MAX_TEVSTAGE) {
                    g_gxState.tevStages[stage].alphaOp.op = (GXTevOp)rfGLCmdReadU8(&reader);
                    g_gxState.tevStages[stage].alphaOp.bias = (GXTevBias)rfGLCmdReadU8(&reader);
                    g_gxState.tevStages[stage].alphaOp.scale = (GXTevScale)rfGLCmdReadU8(&reader);
                    g_gxState.tevStages[stage].alphaOp.clamp = (GXBool)rfGLCmdReadU8(&reader);
                    g_gxState.tevStages[stage].alphaOp.outReg = (GXTevRegID)rfGLCmdReadU8(&reader);
                    setDirty(&g_gxState, RF_DIRTY_TEV);
                } else {
                    reader.offset += 5;
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_TEV_COLOR: {
                GXTevRegID id = (GXTevRegID)rfGLCmdReadU8(&reader);
                GXColor color;
                rfGLCmdReadBytes(&reader, &color, sizeof(color));
                if (id < GX_MAX_TEVREG) {
                    g_gxState.tevRegs[id].r = color.r;
                    g_gxState.tevRegs[id].g = color.g;
                    g_gxState.tevRegs[id].b = color.b;
                    g_gxState.tevRegs[id].a = color.a;
                    setDirty(&g_gxState, RF_DIRTY_TEV);
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_TEV_COLOR_S10: {
                GXTevRegID id = (GXTevRegID)rfGLCmdReadU8(&reader);
                GXColorS10 color;
                rfGLCmdReadBytes(&reader, &color, sizeof(color));
                if (id < GX_MAX_TEVREG) {
                    g_gxState.tevRegs[id] = color;
                    setDirty(&g_gxState, RF_DIRTY_TEV);
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_TEV_KCOLOR: {
                GXTevKColorID id = (GXTevKColorID)rfGLCmdReadU8(&reader);
                GXColor color;
                rfGLCmdReadBytes(&reader, &color, sizeof(color));
                if (id < GX_MAX_KCOLOR) {
                    g_gxState.tevKColors[id] = color;
                    setDirty(&g_gxState, RF_DIRTY_TEV);
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_TEV_KCOLOR_SEL: {
                GXTevStageID stage = (GXTevStageID)rfGLCmdReadU8(&reader);
                if (stage < GX_MAX_TEVSTAGE) {
                    g_gxState.tevStages[stage].kcSel = (GXTevKColorSel)rfGLCmdReadU8(&reader);
                    setDirty(&g_gxState, RF_DIRTY_TEV);
                } else {
                    reader.offset += 1;
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_TEV_KALPHA_SEL: {
                GXTevStageID stage = (GXTevStageID)rfGLCmdReadU8(&reader);
                if (stage < GX_MAX_TEVSTAGE) {
                    g_gxState.tevStages[stage].kaSel = (GXTevKAlphaSel)rfGLCmdReadU8(&reader);
                    setDirty(&g_gxState, RF_DIRTY_TEV);
                } else {
                    reader.offset += 1;
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_TEV_SWAP_MODE: {
                GXTevStageID stage = (GXTevStageID)rfGLCmdReadU8(&reader);
                if (stage < GX_MAX_TEVSTAGE) {
                    g_gxState.tevStages[stage].rasSwap = (GXTevSwapSel)rfGLCmdReadU8(&reader);
                    g_gxState.tevStages[stage].texSwap = (GXTevSwapSel)rfGLCmdReadU8(&reader);
                    setDirty(&g_gxState, RF_DIRTY_TEV);
                } else {
                    reader.offset += 2;
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_TEV_SWAP_MODE_TABLE: {
                GXTevSwapSel table = (GXTevSwapSel)rfGLCmdReadU8(&reader);
                if (table < GX_MAX_TEVSWAP) {
                    g_gxState.tevSwapTable[table].red = (GXTevColorChan)rfGLCmdReadU8(&reader);
                    g_gxState.tevSwapTable[table].green = (GXTevColorChan)rfGLCmdReadU8(&reader);
                    g_gxState.tevSwapTable[table].blue = (GXTevColorChan)rfGLCmdReadU8(&reader);
                    g_gxState.tevSwapTable[table].alpha = (GXTevColorChan)rfGLCmdReadU8(&reader);
                    setDirty(&g_gxState, RF_DIRTY_TEV);
                } else {
                    reader.offset += 4;
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_TEV_ORDER: {
                GXTevStageID stage = (GXTevStageID)rfGLCmdReadU8(&reader);
                if (stage < GX_MAX_TEVSTAGE) {
                    g_gxState.tevStages[stage].texCoordId = (GXTexCoordID)rfGLCmdReadU8(&reader);
                    g_gxState.tevStages[stage].texMapId = (GXTexMapID)rfGLCmdReadU8(&reader);
                    g_gxState.tevStages[stage].channelId = (GXChannelID)rfGLCmdReadU8(&reader);
                    setDirty(&g_gxState, RF_DIRTY_TEV);
                } else {
                    reader.offset += 3;
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_NUM_TEV_STAGES:
                g_gxState.numTevStages = rfGLCmdReadU8(&reader);
                setDirty(&g_gxState, RF_DIRTY_TEV);
                break;

            case RF_GPU_CMD_GX_SET_ALPHA_COMPARE:
                g_gxState.alphaCompare.comp0 = (GXCompare)rfGLCmdReadU8(&reader);
                g_gxState.alphaCompare.ref0 = rfGLCmdReadU8(&reader);
                g_gxState.alphaCompare.op = (GXAlphaOp)rfGLCmdReadU8(&reader);
                g_gxState.alphaCompare.comp1 = (GXCompare)rfGLCmdReadU8(&reader);
                g_gxState.alphaCompare.ref1 = rfGLCmdReadU8(&reader);
                setDirty(&g_gxState, RF_DIRTY_ALPHA);
                break;

            case RF_GPU_CMD_GX_SET_NUM_IND_STAGES:
                g_gxState.numIndStages = rfGLCmdReadU8(&reader);
                setDirty(&g_gxState, RF_DIRTY_INDIRECT);
                break;

            case RF_GPU_CMD_GX_SET_IND_TEX_ORDER: {
                GXIndTexStageID stage = (GXIndTexStageID)rfGLCmdReadU8(&reader);
                if (stage < GX_MAX_INDTEXSTAGE) {
                    g_gxState.indStages[stage].texCoordId = (GXTexCoordID)rfGLCmdReadU8(&reader);
                    g_gxState.indStages[stage].texMapId = (GXTexMapID)rfGLCmdReadU8(&reader);
                    setDirty(&g_gxState, RF_DIRTY_INDIRECT);
                } else {
                    reader.offset += 2;
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_IND_TEX_COORD_SCALE: {
                GXIndTexStageID stage = (GXIndTexStageID)rfGLCmdReadU8(&reader);
                if (stage < GX_MAX_INDTEXSTAGE) {
                    g_gxState.indStages[stage].scaleS = (GXIndTexScale)rfGLCmdReadU8(&reader);
                    g_gxState.indStages[stage].scaleT = (GXIndTexScale)rfGLCmdReadU8(&reader);
                    setDirty(&g_gxState, RF_DIRTY_INDIRECT);
                } else {
                    reader.offset += 2;
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_IND_TEX_MTX: {
                GXIndTexMtxID mtxId = (GXIndTexMtxID)rfGLCmdReadU8(&reader);
                f32 offset[2][3];
                rfGLCmdReadBytes(&reader, offset, sizeof(offset));
                s8 scaleExp = rfGLCmdReadS8(&reader);
                if (mtxId >= GX_ITM_0 && mtxId <= GX_ITM_2) {
                    int idx = mtxId - GX_ITM_0;
                    memcpy(g_gxState.indTexMtx[idx].mtx, offset, sizeof(offset));
                    g_gxState.indTexMtx[idx].scaleExp = (s8)((((s32)scaleExp + 17) & 0x1F) - 17);
                    setDirty(&g_gxState, RF_DIRTY_INDIRECT);
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_TEV_DIRECT: {
                GXTevStageID stage = (GXTevStageID)rfGLCmdReadU8(&reader);
                if (stage < GX_MAX_TEVSTAGE) {
                    RFTevStage* tev = &g_gxState.tevStages[stage];
                    tev->indTexStage = GX_INDTEXSTAGE0;
                    tev->indTexFormat = GX_ITF_8;
                    tev->indTexBiasSel = GX_ITB_NONE;
                    tev->indTexAlphaSel = GX_ITBA_OFF;
                    tev->indTexMtxId = GX_ITM_OFF;
                    tev->indTexWrapS = GX_ITW_OFF;
                    tev->indTexWrapT = GX_ITW_OFF;
                    tev->indTexUseOrigLOD = GX_FALSE;
                    tev->indTexAddPrev = GX_FALSE;
                    setDirty(&g_gxState, RF_DIRTY_TEV | RF_DIRTY_INDIRECT);
                }
                break;
            }

            case RF_GPU_CMD_GX_SET_TEV_INDIRECT: {
                GXTevStageID stage = (GXTevStageID)rfGLCmdReadU8(&reader);
                if (stage < GX_MAX_TEVSTAGE) {
                    RFTevStage* tev = &g_gxState.tevStages[stage];
                    tev->indTexStage = (GXIndTexStageID)rfGLCmdReadU8(&reader);
                    tev->indTexFormat = (GXIndTexFormat)rfGLCmdReadU8(&reader);
                    tev->indTexBiasSel = (GXIndTexBiasSel)rfGLCmdReadU8(&reader);
                    tev->indTexMtxId = (GXIndTexMtxID)rfGLCmdReadU8(&reader);
                    tev->indTexWrapS = (GXIndTexWrap)rfGLCmdReadU8(&reader);
                    tev->indTexWrapT = (GXIndTexWrap)rfGLCmdReadU8(&reader);
                    tev->indTexAddPrev = (GXBool)rfGLCmdReadU8(&reader);
                    tev->indTexUseOrigLOD = (GXBool)rfGLCmdReadU8(&reader);
                    tev->indTexAlphaSel = (GXIndTexAlphaSel)rfGLCmdReadU8(&reader);
                    setDirty(&g_gxState, RF_DIRTY_TEV | RF_DIRTY_INDIRECT);
                } else {
                    reader.offset += 9;
                }
                break;
            }

            case RF_GPU_CMD_GX_LOAD_TEX_OBJ: {
                GXTexMapID id = (GXTexMapID)rfGLCmdReadU8(&reader);
                const void* dataPtr = NULL;
                rfGLCmdReadBytes(&reader, &dataPtr, sizeof(dataPtr));
                u16 width = rfGLCmdReadU16(&reader);
                u16 height = rfGLCmdReadU16(&reader);
                u8 format = rfGLCmdReadU8(&reader);
                u8 wrapS = rfGLCmdReadU8(&reader);
                u8 wrapT = rfGLCmdReadU8(&reader);
                u8 minFilter = rfGLCmdReadU8(&reader);
                u8 magFilter = rfGLCmdReadU8(&reader);
                u32 tlutIdx = rfGLCmdReadU32(&reader);
                f32 lodBias = rfGLCmdReadF32(&reader);
                u8 maxAniso = rfGLCmdReadU8(&reader);
                f32 minLOD = rfGLCmdReadF32(&reader);
                f32 maxLOD = rfGLCmdReadF32(&reader);
                if (id < GX_MAX_TEXMAP) {
                    g_gxState.textures[id].valid = GX_TRUE;
                    g_gxState.textures[id].data = dataPtr;
                    g_gxState.textures[id].width = width;
                    g_gxState.textures[id].height = height;
                    g_gxState.textures[id].format = (GXTexFmt)format;
                    g_gxState.textures[id].wrapS = (GXTexWrapMode)wrapS;
                    g_gxState.textures[id].wrapT = (GXTexWrapMode)wrapT;
                    g_gxState.textures[id].minFilter = (GXTexFilter)minFilter;
                    g_gxState.textures[id].magFilter = (GXTexFilter)magFilter;
                    g_gxState.textures[id].tlutName = tlutIdx;
                    g_gxState.textures[id].lodBias = lodBias;
                    g_gxState.textures[id].maxAniso = maxAniso;
                    g_gxState.textures[id].minLOD = minLOD;
                    g_gxState.textures[id].maxLOD = maxLOD;
                    g_gxState.textures[id].gpuTexture = NULL;
                    setDirty(&g_gxState, RF_DIRTY_TEXTURE);
                }
                break;
            }

            case RF_GPU_CMD_GX_LOAD_TLUT: {
                u32 id = rfGLCmdReadU32(&reader);
                u32 fmt = rfGLCmdReadU32(&reader);
                u16 entries = rfGLCmdReadU16(&reader);
                if (id < GX_MAX_PALETTES) {
                    g_palettes[id].valid = true;
                    g_palettes[id].format = fmt;
                    g_palettes[id].numEntries = entries;
                    s_sharedPalettes[id].valid = true;
                    s_sharedPalettes[id].format = fmt;
                    s_sharedPalettes[id].numEntries = entries;
                    for (u32 i = 0; i < entries; i++) {
                        GXColor rgba = {};
                        const u8* src = reader.data + reader.offset;
                        switch ((GXTlutFmt)fmt) {
                            case GX_TL_IA8:
                                rgba.a = src[0];
                                rgba.r = src[1];
                                rgba.g = src[1];
                                rgba.b = src[1];
                                break;
                            case GX_TL_RGB565: {
                                u16 pixel = (src[0] << 8) | src[1];
                                rgba.r = ((pixel >> 11) & 0x1F) << 3 | (((pixel >> 11) & 0x1F) >> 2);
                                rgba.g = ((pixel >> 5) & 0x3F) << 2 | (((pixel >> 5) & 0x3F) >> 4);
                                rgba.b = (pixel & 0x1F) << 3 | ((pixel & 0x1F) >> 2);
                                rgba.a = 255;
                                break;
                            }
                            case GX_TL_RGB5A3: {
                                u16 pixel = (src[0] << 8) | src[1];
                                if (pixel & 0x8000) {
                                    rgba.r = ((pixel >> 10) & 0x1F) << 3 | (((pixel >> 10) & 0x1F) >> 2);
                                    rgba.g = ((pixel >> 5) & 0x1F) << 3 | (((pixel >> 5) & 0x1F) >> 2);
                                    rgba.b = (pixel & 0x1F) << 3 | ((pixel & 0x1F) >> 2);
                                    rgba.a = 255;
                                } else {
                                    rgba.a = ((pixel >> 12) & 0x7) << 5 | (((pixel >> 12) & 0x7) << 2) | (((pixel >> 12) & 0x7) >> 1);
                                    rgba.r = ((pixel >> 8) & 0xF) << 4 | ((pixel >> 8) & 0xF);
                                    rgba.g = ((pixel >> 4) & 0xF) << 4 | ((pixel >> 4) & 0xF);
                                    rgba.b = (pixel & 0xF) << 4 | (pixel & 0xF);
                                }
                                break;
                            }
                            default:
                                rgba.r = rgba.g = rgba.b = 128;
                                rgba.a = 255;
                                break;
                        }
                        g_palettes[id].rgba[i][0] = rgba.r;
                        g_palettes[id].rgba[i][1] = rgba.g;
                        g_palettes[id].rgba[i][2] = rgba.b;
                        g_palettes[id].rgba[i][3] = rgba.a;
                        s_sharedPalettes[id].rgba[i][0] = rgba.r;
                        s_sharedPalettes[id].rgba[i][1] = rgba.g;
                        s_sharedPalettes[id].rgba[i][2] = rgba.b;
                        s_sharedPalettes[id].rgba[i][3] = rgba.a;
                        reader.offset += 2;
                    }
                } else {
                    reader.offset += (u32)entries * 2u;
                }
                break;
            }

            case RF_GPU_CMD_GX_CALL_DISPLAY_LIST: {
                u32 nbytes = rfGLCmdReadU32(&reader);
                const void* list = reader.data + reader.offset;
                rfGLReplayDisplayListToReplayState(list, nbytes);
                reader.offset += nbytes;
                break;
            }

            case RF_GPU_CMD_INVALID:
            default:
                RF_ERROR("gl", "unknown render command opcode %u", (unsigned)reader.data[reader.offset - 1]);
                return;
        }
    }
}

#undef s_nativeEndianArrays
#undef g_palettes
#undef g_gxState

static void executeColorCopyBlit(const RFGPUEFBCopyCmd& efb, GLuint destTexture) {
    if (!destTexture) return;

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, s_efbCopyFbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                           GL_TEXTURE_2D, destTexture, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, s_resolveFbo);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    rfGLInvalidateCachedDrawState();

    int gameW = s_initParams.gameWidth  > 0 ? s_initParams.gameWidth  : 640;
    int gameH = s_initParams.gameHeight > 0 ? s_initParams.gameHeight : 480;
    RFEfbScaledSrcRect src = {};
    rfEfbCopyScaleSrcRect(efb.srcX, efb.srcY, efb.srcW, efb.srcH, s_renderWidth, s_renderHeight,
                          gameW, gameH, &src);
    if (src.w <= 0 || src.h <= 0) {
        glBindFramebuffer(GL_FRAMEBUFFER, s_offscreenFbo);
        return;
    }

    int srcX1 = src.x + src.w;
    int srcY1 = src.yBottom + src.h;
    const GLenum filter =
        rfEfbCopyUseNearestFilter(efb.nearestFilter) ? GL_NEAREST : GL_LINEAR;

    u16 dstW = 0, dstH = 0;
    gl_efbComputeCap(0, efb.dstW, efb.dstH, &dstW, &dstH);

    glBlitFramebuffer(src.x, src.yBottom, srcX1, srcY1,
                      0, (int)dstH, (int)dstW, 0,
                      GL_COLOR_BUFFER_BIT, filter);

    const int bloomRadius = rfEfbCopyBloomBlurRadius(rfRendererIsBloomBlurEnabled(), efb.isCtf, efb.dstW, efb.dstH, dstW);
    if (bloomRadius > 0) {
        rfEfbBloomBlurGL((unsigned int)destTexture, dstW, dstH, bloomRadius);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, s_offscreenFbo);
    rfGLInvalidateCachedDrawState();
}

static void executeDepthCopyIA8(const RFGPUEFBCopyCmd& efb, GLuint destTex) {
    if (!destTex || !s_depthToIA8Program) return;

    int gameW = s_initParams.gameWidth  > 0 ? s_initParams.gameWidth  : 640;
    int gameH = s_initParams.gameHeight > 0 ? s_initParams.gameHeight : 480;
    RFEfbScaledSrcRect src = {};
    rfEfbCopyScaleSrcRect(efb.srcX, efb.srcY, efb.srcW, efb.srcH, s_renderWidth, s_renderHeight,
                          gameW, gameH, &src);
    if (src.w <= 0 || src.h <= 0) return;

    float nl = (float)src.x / (float)s_renderWidth;
    float nb = (float)src.yBottom / (float)s_renderHeight;
    float nw = (float)src.w  / (float)s_renderWidth;
    float nh = (float)src.h  / (float)s_renderHeight;

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, s_efbCopyFbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                           GL_TEXTURE_2D, destTex, 0);
    glViewport(0, 0, efb.dstW, efb.dstH);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_FALSE);

    glUseProgram(s_depthToIA8Program);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, s_resolveDepthTex);
    if (s_depthToIA8_uDepthTex >= 0) glUniform1i(s_depthToIA8_uDepthTex, 0);
    if (s_depthToIA8_uSrcRect  >= 0) glUniform4f(s_depthToIA8_uSrcRect, nl, nb, nw, nh);
    if (s_depthToIA8_uDstSize  >= 0) glUniform2f(s_depthToIA8_uDstSize, (float)efb.dstW, (float)efb.dstH);

    glBindVertexArray(s_depthToIA8Vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);

    glBindTexture(GL_TEXTURE_2D, 0);
    glUseProgram(0);
    glBindFramebuffer(GL_FRAMEBUFFER, s_offscreenFbo);

    rfGLInvalidateCachedDrawState();
}

static void peekZResolvePending(void) {
    if (!s_cpuDepthBuffer || s_peekZInFlight == 0) return;
    const bool reversedDepth = rfGLReversedDepthActive();

    while (s_peekZInFlight > 0) {
        const int slot = s_peekZRead;
        if (!s_peekZPbo[slot]) {
            peekZPopDlSlot();
            continue;
        }

        u32 sparseCount = s_peekZCount[slot];
        if (sparseCount > RF_GPU_PEEKZ_MAX) sparseCount = RF_GPU_PEEKZ_MAX;

        glBindBuffer(GL_PIXEL_PACK_BUFFER, s_peekZPbo[slot]);
        void* mapped = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0,
                                        (GLsizeiptr)(sparseCount * sizeof(float)),
                                        GL_MAP_READ_BIT);
        if (mapped) {
            float depthSamples[RF_GPU_PEEKZ_MAX];
            const float* src = static_cast<const float*>(mapped);
            for (u32 i = 0; i < sparseCount; i++) {
                float depthVal = src[i];
                if (reversedDepth) depthVal = 1.0f - depthVal;
                depthSamples[i] = depthVal;
                s_cpuDepthBuffer[i] = depthVal;
            }
            glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
            rfRendererPublishDepthSamples(sparseCount, s_peekZPx[slot], s_peekZPy[slot],
                                          depthSamples);
        }
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        s_peekZCount[slot] = 0;
        peekZPopDlSlot();
    }
}

static void readBackDepthToCPU(const RFGPUFrameData* frameData) {
    if (!s_cpuDepthBuffer || !frameData) return;

    peekZResolvePending();

    u32 sparseCount = frameData->peekZRequestCount;
    if (sparseCount == 0) return;
    if (sparseCount > RF_GPU_PEEKZ_MAX) sparseCount = RF_GPU_PEEKZ_MAX;

    const int dlSlot = peekZAcquireDlSlot();
    if (dlSlot < 0) return;

    glBindFramebuffer(GL_READ_FRAMEBUFFER, s_resolveFbo);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, s_peekZPbo[dlSlot]);

    float gameW = s_initParams.gameWidth  > 0 ? (float)s_initParams.gameWidth  : 640.0f;
    float gameH = s_initParams.gameHeight > 0 ? (float)s_initParams.gameHeight : 480.0f;
    float scX = (float)s_renderWidth / gameW;
    float scY = (float)s_renderHeight / gameH;

    for (u32 i = 0; i < sparseCount; i++) {
        u32 px = (u32)(frameData->peekZRequestX[i] * scX);
        u32 py = (u32)(frameData->peekZRequestY[i] * scY);
        if (px >= (u32)s_renderWidth) px = s_renderWidth - 1;
        if (py >= (u32)s_renderHeight) py = s_renderHeight - 1;

        const u32 glY = s_renderHeight - 1 - py;
        glReadPixels(px, glY, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT,
                     (void*)(uintptr_t)(i * sizeof(float)));
        s_peekZPx[dlSlot][i] = frameData->peekZRequestX[i];
        s_peekZPy[dlSlot][i] = frameData->peekZRequestY[i];
    }

    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    s_peekZCount[dlSlot] = sparseCount;
    peekZCommitDlSlot();
}

static GLuint s_pokeZProgram = 0;
static GLint  s_pokeZ_uRect    = -1;
static GLint  s_pokeZ_uRender  = -1;
static GLint  s_pokeZ_uDepth   = -1;
static GLuint s_pokeZVao       = 0;
static GLuint s_pokeZTex       = 0;
static u32    s_pokeZTexW      = 0;
static u32    s_pokeZTexH      = 0;
static std::vector<u32>   s_pokeZDirtyZ24;
static std::vector<float> s_pokeZDepth;

static void rfGLDestroyPokeZ(void) {
    if (s_pokeZProgram) { glDeleteProgram(s_pokeZProgram);      s_pokeZProgram = 0; }
    if (s_pokeZVao)     { glDeleteVertexArrays(1, &s_pokeZVao); s_pokeZVao     = 0; }
    if (s_pokeZTex)     { glDeleteTextures(1, &s_pokeZTex);     s_pokeZTex     = 0; }
    s_pokeZTexW = 0;
    s_pokeZTexH = 0;
}

static bool rfGLCreatePokeZProgram(void) {
    static const char* vsSrc =
        RF_GL_GLSL_VERSION
        "void main() {\n"
        "    vec2 uv = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);\n"
        "    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);\n"
        "}\n";
    static const char* fsSrc =
        RF_GL_GLSL_VERSION
        "uniform sampler2D uDepthTex;\n"
        "uniform vec4 uRect;\n"
        "uniform vec2 uRenderSize;\n"
        "out vec4 fragColor;\n"
        "void main() {\n"
        "    vec2 pos = vec2(gl_FragCoord.x, uRenderSize.y - gl_FragCoord.y);\n"
        "    gl_FragDepth = texelFetch(uDepthTex, ivec2(pos - uRect.xy), 0).r;\n"
        "    fragColor = vec4(0.0);\n"
        "}\n";

    GLuint vs = compileStage(GL_VERTEX_SHADER,   vsSrc);
    GLuint fs = compileStage(GL_FRAGMENT_SHADER, fsSrc);
    if (!vs || !fs) { glDeleteShader(vs); glDeleteShader(fs); return false; }

    s_pokeZProgram = linkSimple(vs, fs);
    glDeleteShader(vs);
    glDeleteShader(fs);
    if (!s_pokeZProgram) return false;

    s_pokeZ_uRect   = glGetUniformLocation(s_pokeZProgram, "uRect");
    s_pokeZ_uRender = glGetUniformLocation(s_pokeZProgram, "uRenderSize");
    s_pokeZ_uDepth  = glGetUniformLocation(s_pokeZProgram, "uDepthTex");
    glGenVertexArrays(1, &s_pokeZVao);
    return true;
}

static void rfGLApplyPokeZ(bool willClearDepth) {
    rainfall::render::efb::pokeZInit();
    if (s_pokeZDirtyZ24.empty())
        s_pokeZDirtyZ24.resize((size_t)rainfall::render::efb::kPokeZWidth *
                               (size_t)rainfall::render::efb::kPokeZHeight);

    rainfall::render::efb::PokeZDirtyRect dirty = {};
    if (!rainfall::render::efb::pokeZTakeDirty(&dirty, s_pokeZDirtyZ24.data(),
                                               (u32)s_pokeZDirtyZ24.size())) {
        if (willClearDepth) rainfall::render::efb::pokeZOnDepthClear();
        return;
    }
    if (!s_pokeZProgram && !rfGLCreatePokeZProgram()) return;

    const float gameW = s_initParams.gameWidth  > 0 ? (float)s_initParams.gameWidth  : 640.0f;
    const float gameH = s_initParams.gameHeight > 0 ? (float)s_initParams.gameHeight : 480.0f;
    const float scaleX = (float)s_renderWidth / gameW;
    const float scaleY = (float)s_renderHeight / gameH;
    float rect[4] = {(float)dirty.x * scaleX, (float)dirty.y * scaleY,
                     (float)dirty.w * scaleX, (float)dirty.h * scaleY};
    if (rect[2] < 1.0f) rect[2] = 1.0f;
    if (rect[3] < 1.0f) rect[3] = 1.0f;

    const u32 count = (u32)dirty.w * dirty.h;
    s_pokeZDepth.resize(count);
    const bool reversed = rfGLReversedDepthActive();
    for (u32 i = 0; i < count; i++) {
        const float rev = rainfall::render::efb::gxZ24ToReversedDepth(s_pokeZDirtyZ24[i]);
        s_pokeZDepth[i] = reversed ? rev : 1.0f - rev;
    }

    if (!s_pokeZTex) glGenTextures(1, &s_pokeZTex);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, s_pokeZTex);
    if (s_pokeZTexW != dirty.w || s_pokeZTexH != dirty.h) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, dirty.w, dirty.h, 0, GL_RED, GL_FLOAT, nullptr);
        s_pokeZTexW = dirty.w;
        s_pokeZTexH = dirty.h;
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, dirty.w, dirty.h, GL_RED, GL_FLOAT, s_pokeZDepth.data());

    GLint sx = (GLint)rect[0];
    GLint sy = (GLint)rect[1];
    GLint sw = (GLint)(rect[2] + 0.5f);
    GLint sh = (GLint)(rect[3] + 0.5f);
    if (sx < 0) { sw += sx; sx = 0; }
    if (sy < 0) { sh += sy; sy = 0; }
    if (sx + sw > s_renderWidth)  sw = s_renderWidth - sx;
    if (sy + sh > s_renderHeight) sh = s_renderHeight - sy;

    if (sw > 0 && sh > 0) {
        glBindFramebuffer(GL_FRAMEBUFFER, s_offscreenFbo);
        glViewport(0, 0, s_renderWidth, s_renderHeight);
        glDepthRange(0.0, 1.0);
        glEnable(GL_SCISSOR_TEST);
        glScissor(sx, s_renderHeight - (sy + sh), sw, sh);
        glDisable(GL_BLEND);
        glDisable(GL_CULL_FACE);
        glDisable(GL_STENCIL_TEST);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_ALWAYS);
        glDepthMask(GL_TRUE);
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);

        glUseProgram(s_pokeZProgram);
        if (s_pokeZ_uDepth  >= 0) glUniform1i(s_pokeZ_uDepth, 0);
        if (s_pokeZ_uRect   >= 0) glUniform4f(s_pokeZ_uRect, rect[0], rect[1], rect[2], rect[3]);
        if (s_pokeZ_uRender >= 0) glUniform2f(s_pokeZ_uRender, (float)s_renderWidth, (float)s_renderHeight);
        glBindVertexArray(s_pokeZVao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindVertexArray(0);
        glUseProgram(0);

        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDisable(GL_SCISSOR_TEST);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    rfGLInvalidateCachedDrawState();
}

static void clearOffscreenWithColor(float r, float g, float b, float a) {
    glBindFramebuffer(GL_FRAMEBUFFER, s_offscreenFbo);
    glViewport(0, 0, s_renderWidth, s_renderHeight);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glClearColor(r, g, b, a);
    glClearDepth(rfGLReversedDepthActive() ? 0.0 : 1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    rfGLInvalidateCachedDrawState();
    rfGLApplyPokeZ(true);
}

static void clearOffscreenEFBRegion(u16 srcX, u16 srcY, u16 srcW, u16 srcH,
                                    float r, float g, float b, float a) {
    const float gameW = s_initParams.gameWidth  > 0 ? (float)s_initParams.gameWidth  : 640.0f;
    const float gameH = s_initParams.gameHeight > 0 ? (float)s_initParams.gameHeight : 480.0f;
    const float scaleX = (float)s_renderWidth / gameW;
    const float scaleY = (float)s_renderHeight / gameH;

    GLint scX = (GLint)(srcX * scaleX);
    GLint scYTop = (GLint)(srcY * scaleY);
    GLsizei scW = (GLsizei)(srcW * scaleX);
    GLsizei scH = (GLsizei)(srcH * scaleY);
    if (scX < 0) { scW += scX; scX = 0; }
    if (scYTop < 0) { scH += scYTop; scYTop = 0; }
    if (scX + scW > s_renderWidth) scW = s_renderWidth - scX;
    if (scYTop + scH > s_renderHeight) scH = s_renderHeight - scYTop;
    if (scW <= 0 || scH <= 0) return;

    glBindFramebuffer(GL_FRAMEBUFFER, s_offscreenFbo);
    glViewport(0, 0, s_renderWidth, s_renderHeight);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glClearDepth(rfGLReversedDepthActive() ? 0.0 : 1.0);
    glDisable(GL_SCISSOR_TEST);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(scX, s_renderHeight - (scYTop + scH), scW, scH);
    glClearColor(r, g, b, a);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    rfGLInvalidateCachedDrawState();
}

static void rfGLSnapshotSceneDepth(const RFGPUFrameData* frameData, u32 startCmd, u32 endCmd) {
    if (!rfGLDrawRangeSamplesSceneDepth(frameData, startCmd, endCmd))
        return;

    s_sceneDepthSnapshotValid = false;
    if (!s_sceneDepthSnapshotFbo || !s_offscreenFbo)
        return;

    glBindFramebuffer(GL_READ_FRAMEBUFFER, s_offscreenFbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, s_sceneDepthSnapshotFbo);
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE);
    rfGLInvalidateCachedDrawState();
    glBlitFramebuffer(0, 0, s_renderWidth, s_renderHeight,
                      0, 0, s_renderWidth, s_renderHeight,
                      GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, s_offscreenFbo);

    s_sceneDepthSnapshotValid = true;
}

extern "C" unsigned int rfGLGetSceneDepthSnapshot(void) {
    return s_sceneDepthSnapshotValid ? s_sceneDepthSnapshotTex : 0;
}

bool RFBackendGL::supportsDepthAwareRefraction() {
    return s_sceneDepthSnapshotTex != 0 && s_sceneDepthSnapshotFbo != 0;
}

static void ensureEfbSavedColorTarget(void) {
    if (s_efbSavedColorFbo) return;
    glGenRenderbuffers(1, &s_efbSavedColorRbo);
    glBindRenderbuffer(GL_RENDERBUFFER, s_efbSavedColorRbo);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, s_renderWidth, s_renderHeight);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);

    glGenFramebuffers(1, &s_efbSavedColorFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, s_efbSavedColorFbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                              GL_RENDERBUFFER, s_efbSavedColorRbo);
    {
        const GLenum drawBufs[] = { GL_COLOR_ATTACHMENT0 };
        glDrawBuffers(1, drawBufs);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, s_offscreenFbo);
}

static void rfGLEfbColorSnapshot(bool save) {
    if (!s_offscreenFbo) return;
    if (save) ensureEfbSavedColorTarget();
    if (!s_efbSavedColorFbo) return;

    glBindFramebuffer(GL_READ_FRAMEBUFFER, save ? s_offscreenFbo : s_efbSavedColorFbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, save ? s_efbSavedColorFbo : s_offscreenFbo);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    rfGLInvalidateCachedDrawState();
    glBlitFramebuffer(0, 0, s_renderWidth, s_renderHeight,
                      0, 0, s_renderWidth, s_renderHeight,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, s_offscreenFbo);
}

static void rfGLFlushDrawRangeToOffscreen(RFGPUFrameData* frameData,
                                          u32 startCmd,
                                          u32 endCmd,
                                          bool clear,
                                          float clearR,
                                          float clearG,
                                          float clearB,
                                          float clearA) {
    glBindFramebuffer(GL_FRAMEBUFFER, s_offscreenFbo);
    glViewport(0, 0, s_renderWidth, s_renderHeight);
    if (clear) {
        glDisable(GL_SCISSOR_TEST);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthMask(GL_TRUE);
        glClearColor(clearR, clearG, clearB, clearA);
        glClearDepth(rfGLReversedDepthActive() ? 0.0 : 1.0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        rfGLInvalidateCachedDrawState();
    }
    rfGLApplyPokeZ(clear);
    rfGLSnapshotSceneDepth(frameData, startCmd, endCmd);
    rfGLFlushDrawCommandRangeInternal(s_vertexBuffer, s_vao, frameData, startCmd, endCmd,
                                      0, 0, s_renderWidth, s_renderHeight);
}

static void rfGLResolveOffscreen(bool resolveDepth = false) {
    glBindFramebuffer(GL_READ_FRAMEBUFFER, s_offscreenFbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, s_resolveFbo);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    rfGLInvalidateCachedDrawState();

    glBlitFramebuffer(0, 0, s_renderWidth, s_renderHeight,
                      0, 0, s_renderWidth, s_renderHeight,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);

    if (resolveDepth) {
        glBlitFramebuffer(0, 0, s_renderWidth, s_renderHeight,
                          0, 0, s_renderWidth, s_renderHeight,
                          GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, s_offscreenFbo);
}

static void rfGLBlitGameToWindow(GLuint colorTex, bool mirror) {
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, s_resolveFbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTex, 0);
    glDrawBuffer(GL_BACK);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glViewport(0, 0, s_windowWidth, s_windowHeight);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    const GLint dstLeft = s_viewportX;
    const GLint dstRight = s_viewportX + s_viewportWidth;
    const GLint dstX0 = mirror ? dstRight : dstLeft;
    const GLint dstY0 = s_windowHeight - (s_viewportY + s_viewportHeight);
    const GLint dstX1 = mirror ? dstLeft : dstRight;
    const GLint dstY1 = dstY0 + s_viewportHeight;
    glBlitFramebuffer(0, 0, s_renderWidth, s_renderHeight,
                      dstX0, dstY0, dstX1, dstY1,
                      GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_resolveColorTex, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    rfGLInvalidateCachedDrawState();
}

static void rfGLPresentOverlayAndSwap(void* imguiDrawData) {
    if (!rfGLIsContextHeld()) {
        if (!rfGLAcquireContext()) return;
        if (s_onGLPresentOverlay) {
            glViewport(0, 0, s_windowWidth, s_windowHeight);
            s_onGLPresentOverlay(s_windowWidth, s_windowHeight);
        }
#if RAINFALL_DEV_MODE
        glViewport(0, 0, s_windowWidth, s_windowHeight);
        rfDevOverlayRenderGL(imguiDrawData);
#endif
        s_window->swapGLBuffers();
        rfGLReleaseContext();
        return;
    }
    if (s_onGLPresentOverlay) {
        glViewport(0, 0, s_windowWidth, s_windowHeight);
        s_onGLPresentOverlay(s_windowWidth, s_windowHeight);
    }
#if RAINFALL_DEV_MODE
    glViewport(0, 0, s_windowWidth, s_windowHeight);
    rfDevOverlayRenderGL(imguiDrawData);
#endif
    s_window->swapGLBuffers();
}

static bool gl_setVSync(bool enabled) {
    return s_window && s_window->setGLSwapInterval(s_glctx, enabled ? 1 : 0);
}

static void gl_applyRenderScale(float scale) {
    if (scale < 1.0f) scale = 1.0f;
    int newW = (int)(s_gameW * scale);
    int newH = (int)(s_gameH * scale);
    if (newW == s_renderWidth && newH == s_renderHeight) return;

    glFinish();

    s_renderWidth  = newW;
    s_renderHeight = newH;

    deleteOffscreenTargets();
    createOffscreenTargets();
    createDepthToIA8Pipeline();
#if RF_POST_PROCESSING
    rfPostProcessGLOnResize((u32)s_renderWidth, (u32)s_renderHeight);
#endif

    free(s_cpuDepthBuffer);
    s_peekZWidth   = (u32)s_renderWidth;
    s_peekZHeight  = (u32)s_renderHeight;
    s_cpuDepthBuffer = (float*)calloc(RF_GPU_PEEKZ_MAX, sizeof(float));
    for (u32 i = 0; i < RF_GPU_PEEKZ_MAX; i++) {
        s_cpuDepthBuffer[i] = 1.0f;
    }
    peekZCreatePbos();
    rfRendererResetDepthCache();

    g_rfRenderState.renderWidth    = s_renderWidth;
    g_rfRenderState.renderHeight   = s_renderHeight;
    g_rfRenderState.cpuDepthBuffer = s_cpuDepthBuffer;
    g_rfRenderState.peekZWidth     = s_peekZWidth;
    g_rfRenderState.peekZHeight    = s_peekZHeight;

    g_rfBackend->setWindowViewport(0, 0, s_renderWidth, s_renderHeight);
}

static void rfGLPrimeFrameEFBTextures(const RFGPUFrameData* frameData) {
    if (!frameData) return;
    for (u32 i = 0; i < frameData->efbCopyCount; i++) {
        const RFGPUEFBCopyCmd& efb = frameData->efbCopies[i];
        if (!efb.destPtr) continue;
        gl_efbGetOrCreate(efb.destPtr, efb.dstW, efb.dstH, efb.isDepth);
        gl_efbNoteIsCtf(efb.destPtr, efb.isCtf);
    }
}

static void rfGLProcessFrame(RFGPUFrameData* frameData) {
    if (!frameData) return;

#if RAINFALL_DEV_MODE
    rfDevStatsBeginFrame();
#endif

    rfGLSetInstancingAllowed(true);
    rfGLFlushDeferredTextureCreates();

    int vsync = s_pendingVSync.exchange(-1, std::memory_order_acquire);
    if (vsync >= 0) {
        gl_setVSync(vsync == 1);
    }

    float pendingScale = s_pendingRenderScale.exchange(-1.0f, std::memory_order_acquire);
    if (pendingScale >= 0.0f) {
        gl_applyRenderScale(pendingScale);
    }

    refreshWindowViewportFromWindow();

    g_rfRenderState.lastDrawCount     = s_lastDrawCount;
    g_rfRenderState.lastPreMergeCount = s_lastPreMergeCount;
    g_rfRenderState.lastVertexBytes   = s_lastVertexBytes;

    if (frameData->commandCount > 0 && (frameData->cpuWriteOffset > 0 || frameData->indexWriteOffset > 0)) {
        uploadFrameVertices(frameData);
    }
    rfGLFlushPersistentVertexUploads();

    gl_textureFlushUploads();
    rfGLPrimeFrameEFBTextures(frameData);
    if (frameData->commandCount > 0 && s_pipelinesReady) {
        rfGLInvalidateCachedDrawState();
        rfGLPrepareUniformStreamsForFrame(frameData);
        rfGLPrepareDrawCommandRange(frameData, 0, frameData->commandCount);
    }

    const float clearR = frameData->clearColor[0];
    const float clearG = frameData->clearColor[1];
    const float clearB = frameData->clearColor[2];
    const float clearA = frameData->clearColor[3];

    bool hasEFBCopies = frameData->efbCopyCount > 0;
    if (hasEFBCopies && s_pipelinesReady) {
        u32 cmdStart = 0;
        u32 efbIdx = 0;
        bool firstPass = true;
        bool efbClearPending = false;
        u16 efbClearX = 0, efbClearY = 0, efbClearW = 0, efbClearH = 0;
        float efbClearR = 0, efbClearG = 0, efbClearB = 0, efbClearA = 0;

        while (cmdStart < frameData->commandCount || efbIdx < frameData->efbCopyCount) {
            u32 curEfb = RF_EFB_SPLIT_NONE;
            u32 cmdEnd = rfEfbSplitFindNext(frameData->efbCopies, frameData->efbCopyCount,
                                            frameData->commandCount, cmdStart, efbIdx, &curEfb);

            if (cmdStart < cmdEnd) {
                rfGLPrepareDrawCommandRange(frameData, cmdStart, cmdEnd);
                if (efbClearPending) {
                    clearOffscreenEFBRegion(efbClearX, efbClearY, efbClearW, efbClearH,
                                            efbClearR, efbClearG, efbClearB, efbClearA);
                }
                rfGLFlushDrawRangeToOffscreen(frameData, cmdStart, cmdEnd,
                                              firstPass, clearR, clearG, clearB, clearA);
                firstPass = false;
                efbClearPending = false;
            }
            else if (firstPass || efbClearPending) {
                if (efbClearPending) {
                    clearOffscreenEFBRegion(efbClearX, efbClearY, efbClearW, efbClearH,
                                            efbClearR, efbClearG, efbClearB, efbClearA);
                } else {
                    clearOffscreenWithColor(clearR, clearG, clearB, clearA);
                }
                firstPass = false;
                efbClearPending = false;
            }

            if (curEfb != RF_EFB_SPLIT_NONE) {
                const RFGPUEFBCopyCmd& efb = frameData->efbCopies[curEfb];
                if (efb.kind != RF_EFB_COPY_KIND_TEXTURE) {
                    rfGLEfbColorSnapshot(efb.kind == RF_EFB_COPY_KIND_SAVE_COLOR);
                    rfGLInvalidateRasterStateAfterPass();
                    efbIdx = curEfb + 1;
                    cmdStart = cmdEnd;
                    continue;
                }
                GLuint destTex = 0;
                destTex = (GLuint)(uintptr_t)gl_efbGetOrCreate(
                    efb.destPtr, efb.dstW, efb.dstH, efb.isDepth);
                gl_efbNoteIsCtf(efb.destPtr, efb.isCtf);
                if (efb.isDepth) {
                    rfGLResolveOffscreen(true);
                    executeDepthCopyIA8(efb, destTex);
                } else {
                    rfGLResolveOffscreen(false);
                    executeColorCopyBlit(efb, destTex);
                }
                rfGLInvalidateRasterStateAfterPass();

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
            rfGLPrepareDrawCommandRange(frameData, cmdStart, frameData->commandCount);
            if (efbClearPending) {
                clearOffscreenEFBRegion(efbClearX, efbClearY, efbClearW, efbClearH,
                                        efbClearR, efbClearG, efbClearB, efbClearA);
            }
            rfGLFlushDrawRangeToOffscreen(frameData, cmdStart, frameData->commandCount,
                                          false, 0, 0, 0, 0);
        }
    } else {
        if (frameData->commandCount > 0 && s_pipelinesReady) {
            rfGLFlushDrawRangeToOffscreen(frameData, 0, frameData->commandCount,
                                          true, clearR, clearG, clearB, clearA);
        } else {
            clearOffscreenWithColor(clearR, clearG, clearB, clearA);
        }
    }

    if (s_vertexBufferFences[s_vertexBufferIdx]) glDeleteSync(s_vertexBufferFences[s_vertexBufferIdx]);
    s_vertexBufferFences[s_vertexBufferIdx] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);

    bool needDepthResolve = (frameData->peekZRequestCount > 0);
#if RF_POST_PROCESSING
    needDepthResolve = needDepthResolve || (rfPostProcessIsActive());
#endif
    rfGLResolveOffscreen(needDepthResolve);
    rfGLServiceScreenshot();
    if (frameData->peekZRequestCount > 0) {
        readBackDepthToCPU(frameData);
    }
    rfGLFlushDeferredTextureCreates();

    GLuint finalColorTex = s_resolveColorTex;
#if RF_POST_PROCESSING
    rfPostProcessGLExecute(s_resolveColorTex, s_resolveDepthTex,
                           (u32)s_renderWidth, (u32)s_renderHeight, &finalColorTex);
#endif
    rfGLBlitGameToWindow(finalColorTex, frameData->mirrorMode != 0);

    rfTextureCacheFlushDeferred();
    g_rfBackend->efbFlushDeferredDestroy();
}

static void rfGLRenderThreadMain(void) {
    if (s_initParams.onRenderThreadStart) {
        s_initParams.onRenderThreadStart(s_initParams.renderThreadUserData);
    }
    for (;;) {
        u32 frameIndex = 0xFFFFFFFFu;
        {
            std::unique_lock<std::mutex> lock(s_threadedState.frameMutex);
            u64 waitStartNs = 0;
            if (!s_threadedState.renderThreadStop && s_threadedState.frameSubmitQueueCount == 0) {
                waitStartNs = rfPlatformGetTicksNS();
            }
            s_threadedState.frameCv.wait(lock, []() {
                return s_threadedState.renderThreadStop ||
                       s_threadedState.frameSubmitQueueCount > 0;
            });
            if (waitStartNs != 0) {
                u64 nowNs = rfPlatformGetTicksNS();
                s_threadedState.renderThreadWaitAccumMs +=
                    rfGPUThreadedNsToMs(nowNs - waitStartNs);
                rfGPUThreadedPublishRenderThreadStats(&s_threadedState, nowNs);
            }

            if (s_threadedState.renderThreadStop) break;
            if (!rfGPUThreadedTryDequeueFrameIndexLocked(&s_threadedState, &frameIndex)) continue;
        }

        if (!rfGLAcquireContext()) {
            RF_ERROR("gl", "SDL_GL_MakeCurrent failed on render thread");
            {
                std::lock_guard<std::mutex> lock(s_threadedState.frameMutex);
                s_threadedState.frameStates[frameIndex] = RF_GPU_FRAME_FREE;
            }
            s_threadedState.frameCv.notify_all();
            rfRenderThreadNoteFrameDone();
            continue;
        }

        u64 frameStartNs = rfPlatformGetTicksNS();
        RFGPUFrameData* processedFrame = &s_frameQueue.frames[frameIndex];

#if RAINFALL_DEV_MODE
        rfDevOverlayBeginFrame();
        processedFrame->imguiDrawData = rfDevOverlayEndFrameUI();
#endif

        rfGLProcessFrame(processedFrame);

#if RAINFALL_DEV_MODE
        rfDevStatsEndFrame(processedFrame->preMergeCommandCount, processedFrame->postMergeCommandCount,
                           processedFrame->cpuWriteOffset, processedFrame->uniformWriteOffset,
                           RF_GPU_RING_BUFFER_SIZE, RF_GPU_UNIFORM_BUFFER_SIZE);
#endif

        rfGLPresentOverlayAndSwap(processedFrame->imguiDrawData);
#if RAINFALL_DEV_MODE
        rfDevOverlayFreeDrawData(processedFrame->imguiDrawData);
        processedFrame->imguiDrawData = nullptr;
#endif

        rfGLReleaseContext();

        {
            std::lock_guard<std::mutex> lock(s_threadedState.frameMutex);
            s_threadedState.frameStates[frameIndex] = RF_GPU_FRAME_FREE;
        }
        s_threadedState.frameCv.notify_all();

        u64 frameEndNs = rfPlatformGetTicksNS();
        s_threadedState.renderFrameAccumMs += rfGPUThreadedNsToMs(frameEndNs - frameStartNs);
        s_threadedState.renderFrameAccumCount++;
        rfGPUThreadedPublishRenderThreadStats(&s_threadedState, frameEndNs);

#if RAINFALL_DEV_MODE
        rfDevOverlaySetRenderStats(g_rfRenderState.lastRenderFrameMs, g_rfRenderState.lastRenderThreadWaitMs,
                                   processedFrame->postMergeCommandCount, processedFrame->preMergeCommandCount);
#endif

        rfRenderThreadNoteFrameDone();
    }
}

static void rfGLReleaseWindow() {
    rfSetActiveWindow(nullptr);
    if (s_window && s_ownsWindow) {
        s_window->destroy();
    }
    s_window = nullptr;
    s_ownsWindow = false;
}

bool RFBackendGL::init(const RFBackendInitParams* params) {
    if (s_initialized) return true;
    if (!params) return false;
    s_initParams    = *params;
    rfGLPipelineSetShaderCacheDir(params->shaderCacheDir);
    rfGLPipelineSetGameBase((float)params->gameWidth, (float)params->gameHeight);
    s_onEvent       = params->onEvent;
    s_getClearColor = params->getClearColor;
    s_onGLPresentOverlay = params->onGLPresentOverlay;

    s_window = params->window ? params->window : &s_ownedWindow;
    s_ownsWindow = params->window == nullptr;
    if (!s_ownsWindow && !s_window->isValid()) {
        RF_ERROR("gl", "host window is not valid");
        rfGLReleaseWindow();
        return false;
    }

    int gameW = params->gameWidth  > 0 ? params->gameWidth  : 640;
    int gameH = params->gameHeight > 0 ? params->gameHeight : 480;
    int winW  = params->windowWidth  > 0 ? params->windowWidth  : 640;
    int winH  = params->windowHeight > 0 ? params->windowHeight : 480;
    if (!s_ownsWindow) {
        s_window->getSizeInPixels(&winW, &winH);
        if (winW <= 0 || winH <= 0) {
            s_window->getSize(&winW, &winH);
        }
    }
    float winAspect = (winH > 0) ? (float)winW / (float)winH : 4.0f / 3.0f;

    int renderW = gameW;
    int renderH = gameH;
    if (winAspect > 4.0f / 3.0f + 0.01f) {
        renderW = (int)(gameH * winAspect);
    }
    s_gameW = renderW;
    s_gameH = gameH;
    s_gameAspectRatio.store((float)renderW / (float)renderH, std::memory_order_relaxed);

    float scale = params->renderScale;
    if (scale < 1.0f) scale = 1.0f;
    s_renderWidth  = (int)(renderW * scale);
    s_renderHeight = (int)(renderH * scale);

    s_windowWidth = s_ownsWindow
        ? (params->windowWidth > 0 ? params->windowWidth : s_renderWidth)
        : (winW > 0 ? winW : s_renderWidth);
    s_windowHeight = s_ownsWindow
        ? (params->windowHeight > 0 ? params->windowHeight : s_renderHeight)
        : (winH > 0 ? winH : s_renderHeight);

    g_rfRenderState.gameWidth       = s_gameW;
    g_rfRenderState.gameHeight      = s_gameH;
    g_rfRenderState.renderWidth     = s_renderWidth;
    g_rfRenderState.renderHeight    = s_renderHeight;
    g_rfRenderState.windowWidth     = s_windowWidth;
    g_rfRenderState.windowHeight    = s_windowHeight;
    g_rfRenderState.gameAspectRatio = s_gameAspectRatio.load(std::memory_order_relaxed);

    RF_INFO("gl", "gl init: gameW=%d gameH=%d winW=%d winH=%d renderW=%d renderH=%d",
            gameW, gameH, winW, winH, s_renderWidth, s_renderHeight);

    if (s_ownsWindow) {
        if (!rfWindowInitSubsystem()) {
            RF_ERROR("gl", "rfWindowInitSubsystem failed");
            rfGLReleaseWindow();
            return false;
        }

        rfWindowConfigureGLAttributes();

        u32 windowFlags = RF_WINDOW_FLAG_OPENGL | RF_WINDOW_FLAG_RESIZABLE;
        if (params->windowMode == RF_WINDOW_MODE_BORDERLESS) {
            windowFlags = RF_WINDOW_FLAG_OPENGL | RF_WINDOW_FLAG_BORDERLESS;
        } else if (params->windowMode == RF_WINDOW_MODE_FULLSCREEN) {
            windowFlags = RF_WINDOW_FLAG_OPENGL | RF_WINDOW_FLAG_FULLSCREEN;
        }

        const char* title = params->windowTitle ? params->windowTitle : "Rainfall";
        if (!s_window->create(title, s_windowWidth, s_windowHeight, windowFlags)) {
            RF_ERROR("gl", "RFWindow::create failed");
            rfGLReleaseWindow();
            return false;
        }

#if !defined(__SWITCH__) && !defined(__ANDROID__) && !PLATFORM_IOS
        s_window->applyWindowMode(static_cast<RFWindowMode>(params->windowMode),
                                  s_windowWidth, s_windowHeight);

        int actualW = 0;
        int actualH = 0;
        s_window->getSizeInPixels(&actualW, &actualH);
        if (actualW <= 0 || actualH <= 0) {
            s_window->getSize(&actualW, &actualH);
        }
        if (actualW > 0 && actualH > 0) {
            s_windowWidth  = actualW;
            s_windowHeight = actualH;
            g_rfRenderState.windowWidth  = s_windowWidth;
            g_rfRenderState.windowHeight = s_windowHeight;
        }
#endif
    }

    s_glctx = s_window->createGLContext();
    if (!s_glctx) {
        RF_ERROR("gl", "createGLContext failed");
        rfGLReleaseWindow();
        return false;
    }
    if (!rfGLAcquireContext()) {
        s_window->destroyGLContext(s_glctx);
        s_glctx = nullptr;
        rfGLReleaseWindow();
        return false;
    }
    s_window->setGLSwapInterval(s_glctx, 0);

    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(rfGLProcAddressLoader))) {
        RF_ERROR("gl", "gladLoadGLLoader failed");
        rfGLReleaseContext();
        s_window->destroyGLContext(s_glctx);
        s_glctx = nullptr;
        rfGLReleaseWindow();
        return false;
    }

    rfSetActiveWindow(s_window);

#if RAINFALL_DEV_MODE
    if (rfDevCommonInit()) {
        rfDevOverlayInitGL(static_cast<SDL_Window*>(s_window->getNativeHandle()));
    }
    s_devInitialized = true;
#endif

    const char* glVersionStr = (const char*)glGetString(GL_VERSION);
    int glMajor = 0;
    int glMinor = 0;
    bool glIsGles = false;
    rfGLParseVersionString(glVersionStr, &glMajor, &glMinor, &glIsGles);

    s_viewportIndexedf = nullptr;
    if (!glIsGles && (glMajor > 4 || (glMajor == 4 && glMinor >= 1) || rfGLHasExtension("GL_ARB_viewport_array"))) {
        s_viewportIndexedf = (RFGLViewportIndexedfProc)rfGLProcAddressLoader("glViewportIndexedf");
    }
    RF_INFO("gl", "GL version: %s", glVersionStr ? glVersionStr : "(unknown)");
    RF_INFO("gl", "GL renderer: %s", glGetString(GL_RENDERER));
    if (glMajor < 3 || (glMajor == 3 && glMinor < 3)) {
        RF_ERROR("gl", "OpenGL 3.3 core required (got %s)",
                 glVersionStr ? glVersionStr : "unknown");
        rfGLReleaseContext();
        s_window->destroyGLContext(s_glctx);
        s_glctx = nullptr;
        rfGLReleaseWindow();
        return false;
    }

    reversedDepth = rfGLEnableClipControl(glMajor, glMinor, glIsGles);
    RF_INFO("gl", "reversed depth: %s", reversedDepth ? "on" : "off");

    s_peekZWidth  = (u32)s_renderWidth;
    s_peekZHeight = (u32)s_renderHeight;
    s_cpuDepthBuffer = (float*)calloc(RF_GPU_PEEKZ_MAX, sizeof(float));
    if (!s_cpuDepthBuffer) {
        RF_ERROR("gl", "Failed to allocate CPU depth buffer");
        rfGLReleaseContext();
        s_window->destroyGLContext(s_glctx);
        s_glctx = nullptr;
        rfGLReleaseWindow();
        return false;
    }
    for (u32 i = 0; i < RF_GPU_PEEKZ_MAX; i++) {
        s_cpuDepthBuffer[i] = 1.0f;
    }
    peekZCreatePbos();
    rfRendererResetDepthCache();

    createOffscreenTargets();
    createDepthToIA8Pipeline();

    glGenVertexArrays(4, s_vaos);
    glGenBuffers(4, s_vertexBuffers);
    glGenBuffers(1, &s_indexBufferGL);
    for (int i = 0; i < 4; i++) {
        glBindVertexArray(s_vaos[i]);
        glBindBuffer(GL_ARRAY_BUFFER, s_vertexBuffers[i]);
        glBufferData(GL_ARRAY_BUFFER, RF_GPU_RING_BUFFER_SIZE, nullptr, GL_STREAM_DRAW);
        rfGLBackendSetupVertexAttribs();
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_indexBufferGL);
    }
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, RF_GPU_RING_BUFFER_SIZE / 4, nullptr, GL_STREAM_DRAW);
    s_vertexBufferIdx = 0;
    s_vertexBuffer = s_vertexBuffers[0];
    s_vao = s_vaos[0];
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    tripleBufferInit(&s_frameQueue,
                               RF_GPU_RING_BUFFER_SIZE,
                               RF_GPU_UNIFORM_BUFFER_SIZE,
                               RF_GPU_MAX_DRAW_COMMANDS);
    g_rfRenderState.frameData = nullptr;

    rfGPUThreadedSubmissionStateReset(&s_threadedState);
#if defined(__APPLE__)
    if (s_ownsWindow) {
        s_threadedState.macosWaitPumpEvent = [](void* event) {
            if (s_onEvent) {
                s_onEvent(event);
            }
        };
    }
#endif
    memset(&s_renderReplayState, 0, sizeof(s_renderReplayState));
    rainfall::gx::state::init(&s_renderReplayState.gxState);

    rfGLBackendBootstrapInit();

    s_initialized = true;

    setWindowViewport(0, 0, s_renderWidth, s_renderHeight);
    recalculateViewport(s_windowWidth, s_windowHeight);

    g_rfRenderState.depthIsSampleable = true;
    g_rfRenderState.hasStencil        = false;
    g_rfRenderState.cpuDepthBuffer    = s_cpuDepthBuffer;
    g_rfRenderState.peekZWidth        = s_peekZWidth;
    g_rfRenderState.peekZHeight       = s_peekZHeight;

    float cr = 0, cg = 0, cb = 0, ca = 1;
    if (s_getClearColor) s_getClearColor(&cr, &cg, &cb, &ca);
    clearOffscreenWithColor(cr, cg, cb, ca);

    s_threadedState.currentWriteFrame =
        rfGPUThreadedAcquireWriteFrameIndexBlocking(&s_threadedState);
    if (s_threadedState.currentWriteFrame == 0xFFFFFFFFu) {
        shutdown();
        return false;
    }
    RFGPUFrameData* initialFrame = &s_frameQueue.frames[s_threadedState.currentWriteFrame];
    reset(initialFrame);
    snapshotFrameClearColor(initialFrame);
    g_rfRenderState.frameData = initialFrame;
    rfSetGPUFrameData(initialFrame);

    rfGLReleaseContext();
    s_renderThread = std::thread(rfGLRenderThreadMain);
    s_threadedState.renderThreadRunning = true;

    s_pipelinesReady = true;
    return true;
}

void RFBackendGL::shutdown() {
    if (!s_initialized) return;

    {
        std::lock_guard<std::mutex> lock(s_threadedState.frameMutex);
        s_threadedState.renderThreadStop = true;
    }
    s_threadedState.frameCv.notify_all();
    if (s_threadedState.renderThreadRunning && s_renderThread.joinable()) {
        s_renderThread.join();
    }
    s_threadedState.renderThreadRunning = false;

    tripleBufferShutdown(&s_frameQueue);

    const bool hasContext = s_glContextLockDepth > 0 || rfGLAcquireContext();
    if (hasContext) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glFinish();

#if RAINFALL_DEV_MODE
        if (s_devInitialized) {
            rfDevCommonShutdown();
            s_devInitialized = false;
        }
#endif

        for (int i = 0; i < 4; i++)
            rfGLWaitAndClearVertexBufferFence(&s_vertexBufferFences[i]);
        rfGLDestroyPersistentVertexPages();

        rfTextureCacheFlushDeferred();
        rfGLBackendBootstrapShutdown();
        deleteOffscreenTargets();

        if (s_vertexBuffers[0]) glDeleteBuffers(4, s_vertexBuffers);
        if (s_vaos[0]) glDeleteVertexArrays(4, s_vaos);
        if (s_indexBufferGL) {
            glDeleteBuffers(1, &s_indexBufferGL);
            s_indexBufferGL = 0;
        }
        peekZDestroyPbos();
        memset(s_vertexBuffers, 0, sizeof(s_vertexBuffers));
        memset(s_vaos, 0, sizeof(s_vaos));
        s_vertexBuffer = 0;
        s_vao = 0;

        rfGLReleaseContext();
    } else {
        memset(s_vertexBufferFences, 0, sizeof(s_vertexBufferFences));
        memset(s_vertexBuffers, 0, sizeof(s_vertexBuffers));
        memset(s_vaos, 0, sizeof(s_vaos));
        s_vertexBuffer = 0;
        s_vao = 0;
        memset(s_peekZPbo, 0, sizeof(s_peekZPbo));
        memset(s_peekZCount, 0, sizeof(s_peekZCount));
        peekZResetDlRing();
        rfGLDiscardPersistentVertexPages();
    }
    if (s_cpuDepthBuffer) { free(s_cpuDepthBuffer); s_cpuDepthBuffer = nullptr; }

    if (s_glctx && s_window) {
        s_window->destroyGLContext(s_glctx);
    }
    s_glctx = nullptr;
    rfGLReleaseWindow();

    g_rfRenderState.frameData      = nullptr;
    g_rfRenderState.cpuDepthBuffer = nullptr;
    rfSetGPUFrameData(nullptr);
    rfGPUThreadedSubmissionStateReset(&s_threadedState);
    memset(&s_renderReplayState, 0, sizeof(s_renderReplayState));
    g_rfRenderState.lastRenderFrameMs = 0.0f;
    g_rfRenderState.lastGameThreadWaitMs = 0.0f;
    g_rfRenderState.lastRenderThreadWaitMs = 0.0f;
    g_rfRenderState.lastGameThreadWaitCount = 0;

    s_pipelinesReady = false;
    s_initialized    = false;
    reversedDepth    = false;
}

bool RFBackendGL::beginFrame() {
    if (!s_initialized) return false;
#if RAINFALL_DEV_MODE
    rfDevStatsBeginFrame();
#endif
    return s_threadedState.currentWriteFrame != 0xFFFFFFFFu;
}

void RFBackendGL::endFrame() {
    if (!s_initialized) return;

    if (s_threadedState.currentWriteFrame == 0xFFFFFFFFu) return;
    const u32 submittedFrame = s_threadedState.currentWriteFrame;
    RFGPUFrameData* submitFrame = &s_frameQueue.frames[submittedFrame];
    snapshotFrameClearColor(submitFrame);
    s_lastPreMergeCount = submitFrame->commandCount;
    s_lastVertexBytes = submitFrame->cpuWriteOffset;
    submitFrame->preMergeCommandCount = submitFrame->commandCount;
    finalizeCommands(submitFrame);
    u32 merged = mergeCommands(submitFrame);
    s_lastDrawCount = submitFrame->commandCount - merged;
    submitFrame->postMergeCommandCount = s_lastDrawCount;

    {
        std::lock_guard<std::mutex> lock(s_threadedState.frameMutex);
        rfGPUThreadedEnqueueFrameLocked(&s_threadedState, submittedFrame);
    }
    s_threadedState.frameCv.notify_all();

    u32 nextFrame = rfGPUThreadedAcquireWriteFrameIndexBlocking(&s_threadedState);

    if (nextFrame == 0xFFFFFFFFu) {
        s_threadedState.currentWriteFrame = 0xFFFFFFFFu;
        g_rfRenderState.frameData = nullptr;
        rfSetGPUFrameData(nullptr);
        return;
    }
    s_threadedState.currentWriteFrame = nextFrame;
    RFGPUFrameData* frameData = &s_frameQueue.frames[nextFrame];
    reset(frameData);
    g_rfRenderState.frameData = frameData;
    rfSetGPUFrameData(frameData);

    rfGLSetInstancingAllowed(true);
}

static void gl_onWindowEvent(void* event, void* userdata) {
    (void)userdata;
#if RAINFALL_DEV_MODE
    rfDevOverlayProcessEvent(static_cast<SDL_Event*>(event));
#endif
    if (s_onEvent) s_onEvent(event);
}

bool RFBackendGL::processEvents() {
    if (!s_initialized) return false;
    if (!s_ownsWindow) return true;
    return rfWindowPollEvent(gl_onWindowEvent, nullptr);
}

void RFBackendGL::setGameAspectRatio(float aspect) {
    if (aspect > 0.1f) {
        s_gameAspectRatio.store(aspect, std::memory_order_relaxed);
        g_rfRenderState.gameAspectRatio = aspect;
    }
}

bool RFBackendGL::depthIsSampleable() {
    return g_rfRenderState.depthIsSampleable;
}
bool RFBackendGL::hasStencil() {
    return g_rfRenderState.hasStencil;
}
float* RFBackendGL::getCPUDepthBuffer() {
    return g_rfRenderState.cpuDepthBuffer;
}
u32 RFBackendGL::getDepthBufferWidth() {
    return g_rfRenderState.peekZWidth;
}
u32 RFBackendGL::getDepthBufferHeight() {
    return g_rfRenderState.peekZHeight;
}
void RFBackendGL::getStats(u32* drawCount, u32* preMergeCount, u32* vertexBytes) {
    if (drawCount)     *drawCount     = g_rfRenderState.lastDrawCount;
    if (preMergeCount) *preMergeCount = g_rfRenderState.lastPreMergeCount;
    if (vertexBytes)   *vertexBytes   = g_rfRenderState.lastVertexBytes;
}

RFGPUHandle RFBackendGL::getNativeDevice() {
    return RF_GPU_HANDLE_NULL;
}

void RFBackendGL::setWindowViewport(int x, int y, int w, int h) {
    s_flushVpX = x; s_flushVpY = y; s_flushVpW = w; s_flushVpH = h;
}
