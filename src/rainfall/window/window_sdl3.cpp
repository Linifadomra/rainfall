#include <string>
#include "rainfall/window.h"
#include "rainfall/platform.h"
#include "rainfall/log.h"

#include <SDL3/SDL.h>

#include <cassert>

namespace rainfall::window {
static SDL_WindowFlags mapWindowFlags(u32 flags) {
    SDL_WindowFlags sdlFlags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (flags & rainfall::window_flags::Resizable)  sdlFlags |= SDL_WINDOW_RESIZABLE;
    if (flags & rainfall::window_flags::Opengl)     sdlFlags |= SDL_WINDOW_OPENGL;
    if (flags & rainfall::window_flags::Borderless) sdlFlags |= SDL_WINDOW_BORDERLESS;
    if (flags & rainfall::window_flags::Fullscreen) sdlFlags |= SDL_WINDOW_FULLSCREEN;
    return sdlFlags;
}
} // namespace rainfall::window


rainfall::Window::~Window() {
    destroy();
}

bool rainfall::Window::create(const char* title, int width, int height, u32 flags) {
    assert(!m_window && "Window is already initialized");
    m_window = SDL_CreateWindow(title, width, height, rainfall::window::mapWindowFlags(flags));
    return m_window != nullptr;
}

void rainfall::Window::destroy() {
    if (!m_window) return;
    SDL_DestroyWindow(static_cast<SDL_Window*>(m_window));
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
        if (w) *w = 0;
        if (h) *h = 0;
        return;
    }
    SDL_GetWindowSize(static_cast<SDL_Window*>(m_window), w, h);
}

void rainfall::Window::getSizeInPixels(int* w, int* h) const {
    if (!m_window) {
        if (w) *w = 0;
        if (h) *h = 0;
        return;
    }
    SDL_GetWindowSizeInPixels(static_cast<SDL_Window*>(m_window), w, h);
}

void rainfall::Window::setSize(int w, int h) {
    if (m_window) SDL_SetWindowSize(static_cast<SDL_Window*>(m_window), w, h);
}

void rainfall::Window::setPosition(int x, int y) {
    if (m_window) SDL_SetWindowPosition(static_cast<SDL_Window*>(m_window), x, y);
}

void rainfall::Window::centerOnScreen() {
    if (m_window) SDL_SetWindowPosition(static_cast<SDL_Window*>(m_window),
                                        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
}

void rainfall::Window::setFullscreen(bool enabled) {
    if (m_window) SDL_SetWindowFullscreen(static_cast<SDL_Window*>(m_window), enabled);
}

void rainfall::Window::setBordered(bool bordered) {
    if (m_window) SDL_SetWindowBordered(static_cast<SDL_Window*>(m_window), bordered);
}

void rainfall::Window::applyWindowMode(rainfall::WindowMode mode, int w, int h) {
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
        case rainfall::WindowMode::Windowed: {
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
            SDL_SetWindowResizable(window, true);
            SDL_SyncWindow(window);
            SDL_SetWindowSize(window, cw, ch);
            SDL_SetWindowPosition(window,
                                  SDL_WINDOWPOS_CENTERED_DISPLAY(display),
                                  SDL_WINDOWPOS_CENTERED_DISPLAY(display));
            SDL_SyncWindow(window);
            break;
        }
        case rainfall::WindowMode::Borderless: {
            SDL_Rect bounds;
            const bool haveBounds = SDL_GetDisplayBounds(display, &bounds);
            if (!isFullscreen && isBorderless && !isMinOrMax &&
                (!haveBounds || (curW == bounds.w && curH == bounds.h &&
                                 curX == bounds.x && curY == bounds.y))) {
                break;
            }
            SDL_SetWindowFullscreen(window, false);
            SDL_SyncWindow(window);
            SDL_RestoreWindow(window);
            SDL_SyncWindow(window);
            SDL_SetWindowResizable(window, false);
            SDL_SetWindowBordered(window, false);
            if (haveBounds) {
                SDL_SetWindowSize(window, bounds.w, bounds.h);
                SDL_SetWindowPosition(window, bounds.x, bounds.y);
            }
            SDL_SyncWindow(window);
            break;
        }
        case rainfall::WindowMode::Fullscreen: {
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
                SDL_SetWindowFullscreenMode(window, nullptr);
            }
            SDL_SetWindowFullscreen(window, true);
            SDL_SyncWindow(window);
            break;
        }
    }
}

bool rainfall::Window::hasInputFocus() const {
    if (!m_window) return false;
    return (SDL_GetWindowFlags(static_cast<SDL_Window*>(m_window)) & SDL_WINDOW_INPUT_FOCUS) != 0;
}

bool rainfall::Window::setRelativeMouseMode(bool enabled) {
    if (!m_window) return false;
    return SDL_SetWindowRelativeMouseMode(static_cast<SDL_Window*>(m_window), enabled);
}

bool rainfall::Window::getRelativeMouseMode() const {
    if (!m_window) return false;
    return SDL_GetWindowRelativeMouseMode(static_cast<SDL_Window*>(m_window));
}

void* rainfall::Window::createGLContext() {
    if (!m_window) return nullptr;
    return SDL_GL_CreateContext(static_cast<SDL_Window*>(m_window));
}

bool rainfall::Window::makeGLCurrent(void* ctx) {
    if (!m_window) return false;
    return SDL_GL_MakeCurrent(static_cast<SDL_Window*>(m_window),
                             static_cast<SDL_GLContext>(ctx));
}

void rainfall::Window::releaseGLCurrent() {
    SDL_GL_MakeCurrent(static_cast<SDL_Window*>(m_window), nullptr);
}

void rainfall::Window::destroyGLContext(void* ctx) {
    if (ctx) SDL_GL_DestroyContext(static_cast<SDL_GLContext>(ctx));
}

bool rainfall::Window::setGLSwapInterval(void* ctx, int interval) {
    (void)ctx;
    return SDL_GL_SetSwapInterval(interval);
}

void rainfall::Window::swapGLBuffers() {
    if (m_window) SDL_GL_SwapWindow(static_cast<SDL_Window*>(m_window));
}

void* rainfall::Window::getGLProcAddress(const char* name) {
    return reinterpret_cast<void*>(SDL_GL_GetProcAddress(name));
}

void rainfall::window::configureGLAttributes() {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    #if RAINFALL_USE_GLES3
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    #else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    #endif
    #if __APPLE__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
    #endif
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
}

bool rainfall::window::initSubsystem() {
    if (SDL_WasInit(SDL_INIT_VIDEO)) return true;
#ifdef SDL_HINT_MAC_PRESS_AND_HOLD
    SDL_SetHint(SDL_HINT_MAC_PRESS_AND_HOLD, "0");
#endif
    const char* videoDriver = SDL_getenv("SDL_VIDEO_DRIVER");
    rainfall::logging::info("window", "SDL_Init VIDEO (SDL_VIDEO_DRIVER=%s)",
            (videoDriver && videoDriver[0]) ? videoDriver : "(auto)");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        rainfall::logging::error("window", "SDL_Init failed: %s", SDL_GetError());
        return false;
    }
    rainfall::logging::info("window", "SDL_Init ok, current video driver=%s",
            SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "(null)");
    return true;
}

void rainfall::window::quitSubsystem() {
    SDL_Quit();
}

bool rainfall::window::pollEvent(void (*onEvent)(void* event, void* userdata), void* userdata) {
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

void rainfall::window::pumpOSMessages() {
    SDL_PumpEvents();
}

bool rainfall::window::eventIsResized(void* event) {
    if (!event) return false;
    return static_cast<SDL_Event*>(event)->type == SDL_EVENT_WINDOW_RESIZED;
}

void rainfall::window::requestClose() {
    SDL_Event event{};
    event.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&event);
}

namespace rainfall::platform {
static std::string s_dataDir;
}

void rainfall::platform::setDataDir(const char* dir) {
    s_dataDir = dir ? dir : "";
}

const char* rainfall::platform::getBasePath() {
    if (!s_dataDir.empty()) return SDL_strdup(s_dataDir.c_str());
    const char* base = SDL_GetBasePath();
    if (!base) return nullptr;
    return SDL_strdup(base);
}

const char* rainfall::platform::getPrefPath(const char* org, const char* app) {
    if (!s_dataDir.empty()) return SDL_strdup(s_dataDir.c_str());
    return SDL_GetPrefPath(org, app);
}

void rainfall::platform::freePath(const char* path) {
    if (path) SDL_free(const_cast<char*>(path));
}

u64 rainfall::platform::getPerformanceCounter() {
    return static_cast<u64>(SDL_GetPerformanceCounter());
}

u64 rainfall::platform::getPerformanceFrequency() {
    return static_cast<u64>(SDL_GetPerformanceFrequency());
}

u64 rainfall::platform::getTicks() {
    return static_cast<u64>(SDL_GetTicks());
}

u64 rainfall::platform::getTicksNS() {
    return static_cast<u64>(SDL_GetTicksNS());
}

void rainfall::platform::delayNS(u64 nanoseconds) {
    SDL_DelayNS(nanoseconds);
}
