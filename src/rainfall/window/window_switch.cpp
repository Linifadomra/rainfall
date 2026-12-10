#include "rainfall/window.h"
#include "rainfall/platform.h"
#include "rainfall/log.h"

#include <switch.h>
#include <switch/display/native_window.h>

#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>

namespace rainfall::window {
inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 720;
} // namespace rainfall::window

namespace rainfall::window {
inline constexpr u64 kHeapReserve = (64ull * 1024 * 1024);
} // namespace rainfall::window

namespace rainfall::window {
std::atomic<bool> g_rfSwitchHasFocus{true};
std::atomic<bool> g_rfSwitchShouldClose{false};
} // namespace rainfall::window


extern "C" {

void __libnx_initheap() {
    extern char* fake_heap_start;
    extern char* fake_heap_end;

    u64 total = 0;
    u64 used  = 0;
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);

    u64 available = (total > used) ? (total - used) : 0;
    u64 budget = (available > rainfall::window::kHeapReserve)
                     ? (available - rainfall::window::kHeapReserve)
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

}

namespace {

NWindow* asNWindow(void* w) {
    return static_cast<NWindow*>(w);
}

bool s_libnxWindowReady = false;
int s_windowWidth = rainfall::window::kDefaultWidth;
int s_windowHeight = rainfall::window::kDefaultHeight;

}

void rainfall::window::configureGLAttributes() {
}

rainfall::Window::~Window() {
    destroy();
}

bool rainfall::Window::create(const char* title, int width, int height, u32 flags) {
    assert(!m_window && "Window is already initialized");
    (void)title;
    (void)flags;

    if (width <= 0) {
        width = rainfall::window::kDefaultWidth;
    }
    if (height <= 0) {
        height = rainfall::window::kDefaultHeight;
    }

    NWindow* window = nwindowGetDefault();
    if (!window) {
        rainfall::logging::error("window", "nwindowGetDefault failed");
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
            rainfall::logging::error("window", "nwindowSetDimensions failed");
            return false;
        }
    }

    s_windowWidth = width;
    s_windowHeight = height;
    m_window = window;
    rainfall::window::g_rfSwitchHasFocus.store(true, std::memory_order_release);
    rainfall::window::g_rfSwitchShouldClose.store(false, std::memory_order_release);
    return true;
}

void rainfall::Window::destroy() {
    m_window = nullptr;
}

bool rainfall::Window::isValid() const {
    return m_window != nullptr;
}

void* rainfall::Window::getNativeHandle() const {
    return m_window;
}

void rainfall::Window::getSize(int* w, int* h) const {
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

void rainfall::Window::getSizeInPixels(int* w, int* h) const {
    getSize(w, h);
}

void rainfall::Window::setSize(int w, int h) {
    if (!m_window) {
        return;
    }
    if (w > 0 && h > 0) {
        nwindowSetDimensions(asNWindow(m_window), static_cast<u32>(w), static_cast<u32>(h));
        s_windowWidth = w;
        s_windowHeight = h;
    }
}

void rainfall::Window::setPosition(int, int) {
}

void rainfall::Window::centerOnScreen() {
}

void rainfall::Window::setFullscreen(bool) {
}

void rainfall::Window::setBordered(bool) {
}

void rainfall::Window::applyWindowMode(rainfall::WindowMode, int w, int h) {
    setSize(w, h);
}

bool rainfall::Window::hasInputFocus() const {
    return rainfall::window::g_rfSwitchHasFocus.load(std::memory_order_acquire);
}

bool rainfall::Window::setRelativeMouseMode(bool) {
    return false;
}

bool rainfall::Window::getRelativeMouseMode() const {
    return false;
}

void* rainfall::Window::createGLContext() {
    return nullptr;
}

bool rainfall::Window::makeGLCurrent(void*) {
    return false;
}

void rainfall::Window::releaseGLCurrent() {
}

void rainfall::Window::destroyGLContext(void*) {
}

bool rainfall::Window::setGLSwapInterval(void*, int) {
    return false;
}

void rainfall::Window::swapGLBuffers() {
}

void* rainfall::Window::getGLProcAddress(const char*) {
    return nullptr;
}

bool rainfall::window::initSubsystem() {
    if (s_libnxWindowReady) {
        return true;
    }
    s_libnxWindowReady = true;
    return true;
}

void rainfall::window::quitSubsystem() {
    s_libnxWindowReady = false;
}

extern "C" void nxOnSwitchAppletPumped(void) __attribute__((weak));

bool rainfall::window::pollEvent(void (*onEvent)(void* event, void* userdata),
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

void rainfall::window::pumpOSMessages() {
}

bool rainfall::window::eventIsResized(void*) {
    return false;
}

void rainfall::window::requestClose() {
    rainfall::window::g_rfSwitchShouldClose.store(true, std::memory_order_release);
}

namespace rainfall::platform {
static char s_dataDir[256] = "/switch/";
}

void rainfall::platform::setDataDir(const char* dir) {
    if (dir && dir[0]) snprintf(s_dataDir, sizeof(s_dataDir), "%s", dir);
}

const char* rainfall::platform::getBasePath() {
    return s_dataDir;
}

const char* rainfall::platform::getPrefPath(const char*, const char*) {
    return s_dataDir;
}

void rainfall::platform::freePath(const char*) {
}

u64 rainfall::platform::getPerformanceCounter() {
    return armGetSystemTick();
}

u64 rainfall::platform::getPerformanceFrequency() {
    return armGetSystemTickFreq();
}

u64 rainfall::platform::getTicks() {
    return armTicksToNs(armGetSystemTick()) / 1000000ull;
}

u64 rainfall::platform::getTicksNS() {
    return armTicksToNs(armGetSystemTick());
}

void rainfall::platform::delayNS(u64 nanoseconds) {
    if (nanoseconds == 0) {
        return;
    }
    svcSleepThread(static_cast<s64>(nanoseconds));
}
