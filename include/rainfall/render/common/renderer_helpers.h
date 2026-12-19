#pragma once

#include "rainfall/platform.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/gpu/viewport_math.h"
#include "rainfall/window.h"

namespace rainfall::renderer::helpers {

using ClearColorFn = void (*)(float*, float*, float*, float*);

inline u32 alignUpU32(u32 value, u32 alignment) {
    return (value + alignment - 1u) & ~(alignment - 1u);
}

inline void snapshotFrameClearColor(rainfall::gpu::FrameData* frameData, ClearColorFn getClearColor) {
    if (!frameData) return;

    float clearR = 0.0f;
    float clearG = 0.0f;
    float clearB = 0.0f;
    float clearA = 1.0f;
    if (getClearColor) {
        getClearColor(&clearR, &clearG, &clearB, &clearA);
    }
    rainfall::frame::setClearColor(frameData, clearR, clearG, clearB, clearA);
}

struct ViewportRect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

inline void applyLetterbox(int windowWidth, int windowHeight, float gameAspect, ViewportRect* out) {
    if (windowWidth <= 0 || windowHeight <= 0) return;
    const rainfall::LetterboxViewport vp =
        rainfall::viewport::computeLetterboxViewport(windowWidth, windowHeight, gameAspect);

    out->x = vp.x;
    out->y = vp.y;
    out->width = vp.width;
    out->height = vp.height;

    g_rfRenderState.viewportX = vp.x;
    g_rfRenderState.viewportY = vp.y;
    g_rfRenderState.viewportWidth = vp.width;
    g_rfRenderState.viewportHeight = vp.height;
    g_rfRenderState.windowWidth = windowWidth;
    g_rfRenderState.windowHeight = windowHeight;
}

inline bool queryWindowPixelSize(rainfall::Window* window, int* outW, int* outH) {
    int w = 0;
    int h = 0;
    window->getSizeInPixels(&w, &h);
    if (w <= 0 || h <= 0) {
        window->getSize(&w, &h);
    }
    if (w <= 0 || h <= 0) return false;
    *outW = w;
    *outH = h;
    return true;
}

inline void releaseOwnedWindow(rainfall::Window*& window, bool& ownsWindow) {
    rainfall::window::setActive(nullptr);
    if (window && ownsWindow) {
        window->destroy();
    }
    window = nullptr;
    ownsWindow = false;
}

} // namespace rainfall::renderer::helpers
