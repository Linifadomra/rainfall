#pragma once
#ifndef RAINFALL_WINDOW_H
#define RAINFALL_WINDOW_H

#include "dolphin/types.h"

enum RFWindowMode {
    RF_WINDOW_MODE_WINDOWED   = 0,
    RF_WINDOW_MODE_BORDERLESS = 1,
    RF_WINDOW_MODE_FULLSCREEN = 2,
};

enum RFWindowFlag : u32 {
    RF_WINDOW_FLAG_RESIZABLE  = 1u << 0,
    RF_WINDOW_FLAG_OPENGL     = 1u << 1,
    RF_WINDOW_FLAG_BORDERLESS = 1u << 2,
    RF_WINDOW_FLAG_FULLSCREEN = 1u << 3,
};

#ifdef __cplusplus

class RFWindow {
public:
    RFWindow() = default;
    ~RFWindow();

    RFWindow(const RFWindow&) = delete;
    RFWindow& operator=(const RFWindow&) = delete;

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
    void applyWindowMode(RFWindowMode mode, int w, int h);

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

extern "C" {
#else
typedef struct RFWindow RFWindow;
#endif

void rfSetActiveWindow(RFWindow* window);

void rfWindowConfigureGLAttributes(void);

bool rfWindowInitSubsystem(void);
void rfWindowQuitSubsystem(void);

bool rfWindowPollEvent(void (*onEvent)(void* event, void* userdata), void* userdata);

void rfWindowPumpOSMessages(void);

bool rfWindowEventIsResized(void* event);

#ifdef __cplusplus
}
#endif

#endif
