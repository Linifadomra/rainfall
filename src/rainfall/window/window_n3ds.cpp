
#include "rainfall/platform/n3ds_runtime.h"
#include "rainfall/window.h"

namespace {

constexpr int kScreenWidth = 400;
constexpr int kScreenHeight = 240;

void* const kWindowToken = reinterpret_cast<void*>(1);

}

RFWindow::~RFWindow() { destroy(); }

bool RFWindow::create(const char* title, int width, int height, u32 flags) {
    (void)title;
    (void)width;
    (void)height;
    (void)flags;
    m_window = kWindowToken;
    return true;
}

void RFWindow::destroy() { m_window = nullptr; }

bool RFWindow::isValid() const { return m_window != nullptr; }

void* RFWindow::getNativeHandle() const { return nullptr; }

void RFWindow::getSize(int* w, int* h) const {
    if (w) *w = kScreenWidth;
    if (h) *h = kScreenHeight;
}

void RFWindow::getSizeInPixels(int* w, int* h) const { getSize(w, h); }

void RFWindow::setSize(int w, int h) {
    (void)w;
    (void)h;
}

void RFWindow::setPosition(int x, int y) {
    (void)x;
    (void)y;
}

void RFWindow::centerOnScreen() {}

void RFWindow::setFullscreen(bool enabled) { (void)enabled; }

void RFWindow::setBordered(bool bordered) { (void)bordered; }

void RFWindow::applyWindowMode(RFWindowMode mode, int w, int h) {
    (void)mode;
    (void)w;
    (void)h;
}

bool RFWindow::hasInputFocus() const {
    return !rfN3dsPlatformIsSuspended();
}

bool RFWindow::setRelativeMouseMode(bool enabled) {
    (void)enabled;
    return false;
}

bool RFWindow::getRelativeMouseMode() const { return false; }

void* RFWindow::createGLContext() { return nullptr; }

bool RFWindow::makeGLCurrent(void* ctx) {
    (void)ctx;
    return false;
}

void RFWindow::releaseGLCurrent() {}

void RFWindow::destroyGLContext(void* ctx) { (void)ctx; }

bool RFWindow::setGLSwapInterval(void* ctx, int interval) {
    (void)ctx;
    (void)interval;
    return false;
}

void RFWindow::swapGLBuffers() {}

void* RFWindow::getGLProcAddress(const char* name) {
    (void)name;
    return nullptr;
}

extern "C" void rfWindowConfigureGLAttributes(void) {}

extern "C" bool rfWindowInitSubsystem(void) {
    rfN3dsPlatformResetEvents();
    return true;
}

extern "C" void rfWindowQuitSubsystem(void) { rfN3dsPlatformResetEvents(); }

extern "C" bool rfWindowPollEvent(void (*onEvent)(void* event, void* userdata),
                                  void* userdata) {
    RFN3DSPlatformEvent event;
    if (!rfN3dsPlatformPopEvent(&event)) return false;

    if (onEvent) onEvent(&event, userdata);
    return true;
}

extern "C" bool rfWindowEventIsResized(void* event) {
    (void)event;
    return false;
}
