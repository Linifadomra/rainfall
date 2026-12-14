#pragma once
#ifndef RAINFALL_WINDOW_H
#define RAINFALL_WINDOW_H

#include "dolphin/types.h"

namespace rainfall {
enum class WindowMode {
    Windowed = 0,
    Borderless = 1,
    Fullscreen = 2,
};
} // namespace rainfall

namespace rainfall::window_flags {
inline constexpr u32 Resizable = 1u << 0;
inline constexpr u32 Opengl = 1u << 1;
inline constexpr u32 Borderless = 1u << 2;
inline constexpr u32 Fullscreen = 1u << 3;
} // namespace rainfall::window_flags

#ifdef __cplusplus

namespace rainfall {
class Window {
public:
    Window() = default;
    ~Window();

    Window(const rainfall::Window&) = delete;
    rainfall::Window& operator=(const rainfall::Window&) = delete;

    bool create(const char* title, int width, int height, u32 flags);
    void destroy();

    bool isValid() const;
    explicit operator bool() const { return isValid(); }

    void* getNativeHandle() const;

    void getSize(int* w, int* h) const;
    void getSizeInPixels(int* w, int* h) const;
    void setSize(int w, int h);
    void setPosition(int x, int y);
    void centerOnScreen();
    void setFullscreen(bool enabled);
    void setBordered(bool bordered);
    void applyWindowMode(rainfall::WindowMode mode, int w, int h);

    bool hasInputFocus() const;
    bool setRelativeMouseMode(bool enabled);
    bool getRelativeMouseMode() const;

    void* createGLContext();
    bool makeGLCurrent(void* ctx);
    void releaseGLCurrent();
    void destroyGLContext(void* ctx);
    bool setGLSwapInterval(void* ctx, int interval);
    void swapGLBuffers();
    void* getGLProcAddress(const char* name);

private:
    void* m_window = nullptr;
};
} // namespace rainfall

#endif

namespace rainfall::window {

void setActive(rainfall::Window* window);

void configureGLAttributes();

bool initSubsystem();
void quitSubsystem();

bool pollEvent(void (*onEvent)(void* event, void* userdata), void* userdata);

void pumpOSMessages();

bool eventIsResized(void* event);

void requestClose();

} // namespace rainfall::window

#endif
