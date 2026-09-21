#include "rainfall/window.h"
#include "rainfall/platform.h"
#include "rainfall/log.h"

#include <switch.h>
#include <switch/display/native_window.h>

#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>

#define RF_SWITCH_DEFAULT_WIDTH  1280
#define RF_SWITCH_DEFAULT_HEIGHT 720

#define RF_SWITCH_HEAP_RESERVE (64ull * 1024 * 1024)

extern "C" std::atomic<bool> g_rfSwitchHasFocus;
extern "C" std::atomic<bool> g_rfSwitchShouldClose;
std::atomic<bool> g_rfSwitchHasFocus{true};
std::atomic<bool> g_rfSwitchShouldClose{false};

#ifdef __cplusplus
extern "C" {
#endif

void __libnx_initheap(void) {
    extern char* fake_heap_start;
    extern char* fake_heap_end;

    u64 total = 0;
    u64 used  = 0;
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);

    u64 available = (total > used) ? (total - used) : 0;
    u64 budget = (available > RF_SWITCH_HEAP_RESERVE)
                     ? (available - RF_SWITCH_HEAP_RESERVE)
                     : 0;

    u64 spare = budget & ~u64(0x1FFFFF);

    char*  start      = nullptr;
    char*  end        = nullptr;
    u64    heapInUse  = 0;
    bool   canResize  = true;

    if (envHasHeapOverride()) {
        start = static_cast<char*>(envGetHeapOverrideAddr());
        end   = start + envGetHeapOverrideSize();

        MemoryInfo info  = {};
        u32        pages = 0;
        canResize = R_SUCCEEDED(svcQueryMemory(&info, &pages, reinterpret_cast<u64>(start))) &&
                    info.type == MemType_Heap && info.size != 0;
        if (canResize)
            heapInUse = info.size;
    }

    if (spare != 0 && canResize) {
        void* base = nullptr;
        if (R_SUCCEEDED(svcSetHeapSize(&base, heapInUse + spare)) && base != nullptr) {
            char* grownEnd = static_cast<char*>(base) + heapInUse + spare;
            if (start == nullptr)
                start = static_cast<char*>(base);
            if (grownEnd > end)
                end = grownEnd;
        }
    }

    if (start == nullptr || end <= start)
        diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_HeapAllocFailed));

    fake_heap_start = start;
    fake_heap_end   = end;
}

#ifdef __cplusplus
}
#endif

namespace {

NWindow* asNWindow(void* w) {
    return static_cast<NWindow*>(w);
}

bool s_libnxWindowReady = false;
int s_windowWidth = RF_SWITCH_DEFAULT_WIDTH;
int s_windowHeight = RF_SWITCH_DEFAULT_HEIGHT;

}

extern "C" void rfWindowConfigureGLAttributes(void) {
}

RFWindow::~RFWindow() {
    destroy();
}

bool RFWindow::create(const char* title, int width, int height, u32 flags) {
    assert(!m_window && "Window is already initialized");
    (void)title;
    (void)flags;

    if (width <= 0) {
        width = RF_SWITCH_DEFAULT_WIDTH;
    }
    if (height <= 0) {
        height = RF_SWITCH_DEFAULT_HEIGHT;
    }

    NWindow* window = nwindowGetDefault();
    if (!window) {
        RF_ERROR("window", "nwindowGetDefault failed");
        return false;
    }

    nwindowReleaseBuffers(window);
    window->format = ~0U;
    window->usage = 0;

    u32 curW = 0;
    u32 curH = 0;
    const bool sameSize =
        R_SUCCEEDED(nwindowGetDimensions(window, &curW, &curH)) &&
        curW == static_cast<u32>(width) &&
        curH == static_cast<u32>(height);
    if (!sameSize) {
        if (R_FAILED(nwindowSetDimensions(window, static_cast<u32>(width),
                                          static_cast<u32>(height)))) {
            RF_ERROR("window", "nwindowSetDimensions failed");
            return false;
        }
    }

    s_windowWidth = width;
    s_windowHeight = height;
    m_window = window;
    g_rfSwitchHasFocus.store(true, std::memory_order_release);
    g_rfSwitchShouldClose.store(false, std::memory_order_release);
    return true;
}

void RFWindow::destroy() {
    m_window = nullptr;
}

bool RFWindow::isValid() const {
    return m_window != nullptr;
}

void* RFWindow::getNativeHandle() const {
    return m_window;
}

void RFWindow::getSize(int* w, int* h) const {
    if (!m_window) {
        if (w) {
            *w = 0;
        }
        if (h) {
            *h = 0;
        }
        return;
    }
    if (w) {
        *w = s_windowWidth;
    }
    if (h) {
        *h = s_windowHeight;
    }
}

void RFWindow::getSizeInPixels(int* w, int* h) const {
    getSize(w, h);
}

void RFWindow::setSize(int w, int h) {
    if (!m_window) {
        return;
    }
    if (w > 0 && h > 0) {
        nwindowSetDimensions(asNWindow(m_window), static_cast<u32>(w), static_cast<u32>(h));
        s_windowWidth = w;
        s_windowHeight = h;
    }
}

void RFWindow::setPosition(int, int) {
}

void RFWindow::centerOnScreen() {
}

void RFWindow::setFullscreen(bool) {
}

void RFWindow::setBordered(bool) {
}

void RFWindow::applyWindowMode(RFWindowMode, int w, int h) {
    setSize(w, h);
}

bool RFWindow::hasInputFocus() const {
    return g_rfSwitchHasFocus.load(std::memory_order_acquire);
}

bool RFWindow::setRelativeMouseMode(bool) {
    return false;
}

bool RFWindow::getRelativeMouseMode() const {
    return false;
}

void* RFWindow::createGLContext() {
    return nullptr;
}

bool RFWindow::makeGLCurrent(void*) {
    return false;
}

void RFWindow::releaseGLCurrent() {
}

void RFWindow::destroyGLContext(void*) {
}

bool RFWindow::setGLSwapInterval(void*, int) {
    return false;
}

void RFWindow::swapGLBuffers() {
}

void* RFWindow::getGLProcAddress(const char*) {
    return nullptr;
}

extern "C" bool rfWindowInitSubsystem(void) {
    if (s_libnxWindowReady) {
        return true;
    }
    s_libnxWindowReady = true;
    return true;
}

extern "C" void rfWindowQuitSubsystem(void) {
    s_libnxWindowReady = false;
}

extern "C" void nxOnSwitchAppletPumped(void) __attribute__((weak));

extern "C" bool rfWindowPollEvent(void (*onEvent)(void* event, void* userdata),
                                  void* userdata) {
    if (onEvent) {
        onEvent(nullptr, userdata);
    }
    if (g_rfSwitchShouldClose.load(std::memory_order_acquire)) {
        return false;
    }
    if (!appletMainLoop()) {
        return false;
    }
    if (nxOnSwitchAppletPumped) {
        nxOnSwitchAppletPumped();
    }
    return true;
}

extern "C" void rfWindowPumpOSMessages(void) {
}

extern "C" bool rfWindowEventIsResized(void*) {
    return false;
}

extern "C" const char* rfPlatformGetBasePath(void) {
    return "sdmc:/switch/tpnx/";
}

extern "C" const char* rfPlatformGetPrefPath(const char*, const char*) {
    return "sdmc:/switch/tpnx/";
}

extern "C" void rfPlatformFree(const char*) {
}

extern "C" u64 rfPlatformGetPerformanceCounter(void) {
    return armGetSystemTick();
}

extern "C" u64 rfPlatformGetPerformanceFrequency(void) {
    return armGetSystemTickFreq();
}

extern "C" u64 rfPlatformGetTicks(void) {
    return armTicksToNs(armGetSystemTick()) / 1000000ull;
}

extern "C" u64 rfPlatformGetTicksNS(void) {
    return armTicksToNs(armGetSystemTick());
}

extern "C" void rfPlatformDelayNS(u64 nanoseconds) {
    if (nanoseconds == 0) {
        return;
    }
    svcSleepThread(static_cast<s64>(nanoseconds));
}
