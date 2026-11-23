#include "rainfall/window.h"
#include "rainfall/platform.h"
#include "rainfall/log.h"

#include <SDL3/SDL.h>

#include <cassert>

static SDL_WindowFlags mapWindowFlags(u32 flags) {
    SDL_WindowFlags sdlFlags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (flags & RF_WINDOW_FLAG_RESIZABLE)  sdlFlags |= SDL_WINDOW_RESIZABLE;
    if (flags & RF_WINDOW_FLAG_OPENGL)     sdlFlags |= SDL_WINDOW_OPENGL;
    if (flags & RF_WINDOW_FLAG_BORDERLESS) sdlFlags |= SDL_WINDOW_BORDERLESS;
    if (flags & RF_WINDOW_FLAG_FULLSCREEN) sdlFlags |= SDL_WINDOW_FULLSCREEN;
    return sdlFlags;
}

RFWindow::~RFWindow() {
    destroy();
}

bool RFWindow::create(const char* title, int width, int height, u32 flags) {
    assert(!m_window && "Window is already initialized");
    m_window = SDL_CreateWindow(title, width, height, mapWindowFlags(flags));
    return m_window != nullptr;
}

void RFWindow::destroy() {
    if (!m_window) return;
    SDL_DestroyWindow(static_cast<SDL_Window*>(m_window));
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
        if (w) *w = 0;
        if (h) *h = 0;
        return;
    }
    SDL_GetWindowSize(static_cast<SDL_Window*>(m_window), w, h);
}

void RFWindow::getSizeInPixels(int* w, int* h) const {
    if (!m_window) {
        if (w) *w = 0;
        if (h) *h = 0;
        return;
    }
    SDL_GetWindowSizeInPixels(static_cast<SDL_Window*>(m_window), w, h);
}

void RFWindow::setSize(int w, int h) {
    if (m_window) SDL_SetWindowSize(static_cast<SDL_Window*>(m_window), w, h);
}

void RFWindow::setPosition(int x, int y) {
    if (m_window) SDL_SetWindowPosition(static_cast<SDL_Window*>(m_window), x, y);
}

void RFWindow::centerOnScreen() {
    if (m_window) SDL_SetWindowPosition(static_cast<SDL_Window*>(m_window),
                                        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
}

void RFWindow::setFullscreen(bool enabled) {
    if (m_window) SDL_SetWindowFullscreen(static_cast<SDL_Window*>(m_window), enabled);
}

void RFWindow::setBordered(bool bordered) {
    if (m_window) SDL_SetWindowBordered(static_cast<SDL_Window*>(m_window), bordered);
}

void RFWindow::applyWindowMode(RFWindowMode mode, int w, int h) {
    if (!m_window) return;
    SDL_Window* window = static_cast<SDL_Window*>(m_window);

    SDL_SyncWindow(window);
    SDL_DisplayID display = SDL_GetDisplayForWindow(window);
    if (!display) display = SDL_GetPrimaryDisplay();

    const SDL_WindowFlags flags = SDL_GetWindowFlags(window);
    const bool isFullscreen = (flags & SDL_WINDOW_FULLSCREEN) != 0;
    const bool isBorderless = (flags & SDL_WINDOW_BORDERLESS) != 0;
    const bool isMinOrMax   = (flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_MAXIMIZED)) != 0;
    int curW = 0, curH = 0, curX = 0, curY = 0;
    SDL_GetWindowSize(window, &curW, &curH);
    SDL_GetWindowPosition(window, &curX, &curY);

    switch (mode) {
        case RF_WINDOW_MODE_WINDOWED: {
            int cw = w;
            int ch = h;
            SDL_Rect usable;
            if (SDL_GetDisplayUsableBounds(display, &usable)) {
                int top = 0, left = 0, bottom = 0, right = 0;
                if (!SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right) || top <= 0) {
                    top = 32;
                    left = 8;
                    bottom = 8;
                    right = 8;
                }
                const int maxW = usable.w - left - right;
                const int maxH = usable.h - top - bottom;
                if (maxW > 0 && cw > maxW) cw = maxW;
                if (maxH > 0 && ch > maxH) ch = maxH;
            }
            if (!isFullscreen && !isBorderless && !isMinOrMax && curW == cw && curH == ch) {
                break;
            }
            SDL_SetWindowFullscreen(window, false);
            SDL_SyncWindow(window);
            SDL_RestoreWindow(window);
            SDL_SetWindowBordered(window, true);
            SDL_SyncWindow(window);
            SDL_SetWindowSize(window, cw, ch);
            SDL_SetWindowPosition(window,
                                  SDL_WINDOWPOS_CENTERED_DISPLAY(display),
                                  SDL_WINDOWPOS_CENTERED_DISPLAY(display));
            SDL_SyncWindow(window);
            break;
        }
        case RF_WINDOW_MODE_BORDERLESS: {
            SDL_Rect bounds;
            const bool haveBounds = SDL_GetDisplayBounds(display, &bounds);
            if (!isFullscreen && isBorderless && !isMinOrMax &&
                (!haveBounds || (curW == bounds.w && curH == bounds.h &&
                                 curX == bounds.x && curY == bounds.y))) {
                break;
            }
            SDL_SetWindowFullscreen(window, false);
            SDL_SyncWindow(window);
            SDL_SetWindowBordered(window, false);
            if (haveBounds) {
                SDL_SetWindowSize(window, bounds.w, bounds.h);
                SDL_SetWindowPosition(window, bounds.x, bounds.y);
            }
            SDL_SyncWindow(window);
            break;
        }
        case RF_WINDOW_MODE_FULLSCREEN: {
            if (isFullscreen && !isMinOrMax) break;
            int targetW = w;
            int targetH = h;
            const SDL_DisplayMode* desktop = SDL_GetDesktopDisplayMode(display);
            if (desktop) {
                targetW = desktop->w;
                targetH = desktop->h;
            }
            SDL_DisplayMode closest;
            if (SDL_GetClosestFullscreenDisplayMode(display, targetW, targetH, 0.0f, true, &closest)) {
                SDL_SetWindowFullscreenMode(window, &closest);
            } else {
                SDL_SetWindowFullscreenMode(window, NULL);
            }
            SDL_SetWindowFullscreen(window, true);
            SDL_SyncWindow(window);
            break;
        }
    }
}

bool RFWindow::hasInputFocus() const {
    if (!m_window) return false;
    return (SDL_GetWindowFlags(static_cast<SDL_Window*>(m_window)) & SDL_WINDOW_INPUT_FOCUS) != 0;
}

bool RFWindow::setRelativeMouseMode(bool enabled) {
    if (!m_window) return false;
    return SDL_SetWindowRelativeMouseMode(static_cast<SDL_Window*>(m_window), enabled);
}

bool RFWindow::getRelativeMouseMode() const {
    if (!m_window) return false;
    return SDL_GetWindowRelativeMouseMode(static_cast<SDL_Window*>(m_window));
}

void* RFWindow::createGLContext() {
    if (!m_window) return nullptr;
    return SDL_GL_CreateContext(static_cast<SDL_Window*>(m_window));
}

bool RFWindow::makeGLCurrent(void* ctx) {
    if (!m_window) return false;
    return SDL_GL_MakeCurrent(static_cast<SDL_Window*>(m_window),
                             static_cast<SDL_GLContext>(ctx));
}

void RFWindow::releaseGLCurrent() {
    SDL_GL_MakeCurrent(static_cast<SDL_Window*>(m_window), nullptr);
}

void RFWindow::destroyGLContext(void* ctx) {
    if (ctx) SDL_GL_DestroyContext(static_cast<SDL_GLContext>(ctx));
}

bool RFWindow::setGLSwapInterval(void* ctx, int interval) {
    (void)ctx;
    return SDL_GL_SetSwapInterval(interval);
}

void RFWindow::swapGLBuffers() {
    if (m_window) SDL_GL_SwapWindow(static_cast<SDL_Window*>(m_window));
}

void* RFWindow::getGLProcAddress(const char* name) {
    return reinterpret_cast<void*>(SDL_GL_GetProcAddress(name));
}

extern "C" void rfWindowConfigureGLAttributes(void) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
}

extern "C" bool rfWindowInitSubsystem(void) {
    if (SDL_WasInit(SDL_INIT_VIDEO)) return true;
#ifdef SDL_HINT_MAC_PRESS_AND_HOLD
    SDL_SetHint(SDL_HINT_MAC_PRESS_AND_HOLD, "0");
#endif
    const char* videoDriver = SDL_getenv("SDL_VIDEO_DRIVER");
    RF_INFO("window", "SDL_Init VIDEO (SDL_VIDEO_DRIVER=%s)",
            (videoDriver && videoDriver[0]) ? videoDriver : "(auto)");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        RF_ERROR("window", "SDL_Init failed: %s", SDL_GetError());
        return false;
    }
    RF_INFO("window", "SDL_Init ok, current video driver=%s",
            SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "(null)");
    return true;
}

extern "C" void rfWindowQuitSubsystem(void) {
    SDL_Quit();
}

extern "C" bool rfWindowPollEvent(void (*onEvent)(void* event, void* userdata), void* userdata) {
    static bool s_quitLatched = false;
    if (s_quitLatched) {
        return false;
    }

    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT ||
            event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
            s_quitLatched = true;
            return false;
        }
        if (onEvent) {
            onEvent(&event, userdata);
        }
    }
    return true;
}

extern "C" void rfWindowPumpOSMessages(void) {
    SDL_PumpEvents();
}

extern "C" bool rfWindowEventIsResized(void* event) {
    if (!event) return false;
    return static_cast<SDL_Event*>(event)->type == SDL_EVENT_WINDOW_RESIZED;
}

extern "C" const char* rfPlatformGetBasePath(void) {
    const char* base = SDL_GetBasePath();
    if (!base) return nullptr;
    return SDL_strdup(base);
}

extern "C" const char* rfPlatformGetPrefPath(const char* org, const char* app) {
    return SDL_GetPrefPath(org, app);
}

extern "C" void rfPlatformFree(const char* path) {
    if (path) SDL_free(const_cast<char*>(path));
}

extern "C" u64 rfPlatformGetPerformanceCounter(void) {
    return static_cast<u64>(SDL_GetPerformanceCounter());
}

extern "C" u64 rfPlatformGetPerformanceFrequency(void) {
    return static_cast<u64>(SDL_GetPerformanceFrequency());
}

extern "C" u64 rfPlatformGetTicks(void) {
    return static_cast<u64>(SDL_GetTicks());
}

extern "C" u64 rfPlatformGetTicksNS(void) {
    return static_cast<u64>(SDL_GetTicksNS());
}

extern "C" void rfPlatformDelayNS(u64 nanoseconds) {
    SDL_DelayNS(nanoseconds);
}
