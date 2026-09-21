#include "rainfall/render/rf/widescreen.h"
#include "rainfall/render/rf/renderer.h"

#include <atomic>

static std::atomic<int> s_enabled(0);
static std::atomic<float> s_baseAspect(4.0f / 3.0f);
static std::atomic<float> s_maxAspect(0.0f);
static std::atomic<float> s_aspect(4.0f / 3.0f);
static std::atomic<float> s_scale(1.0f);
static std::atomic<int> s_orthoMode(RF_WIDESCREEN_ORTHO_PILLARBOX);
static std::atomic<float> s_appliedAspect(0.0f);

extern "C" void rfWidescreenSetEnabled(int enabled)
{
    const int wasEnabled = s_enabled.exchange(enabled ? 1 : 0, std::memory_order_relaxed);
    if (wasEnabled && !enabled) {
        const float base = s_baseAspect.load(std::memory_order_relaxed);
        s_aspect.store(base, std::memory_order_relaxed);
        s_scale.store(1.0f, std::memory_order_relaxed);
        s_appliedAspect.store(base, std::memory_order_relaxed);
        rfRendererSetGameAspectRatio(base);
    }
}

extern "C" int rfWidescreenIsEnabled(void)
{
    return s_enabled.load(std::memory_order_relaxed);
}

extern "C" void rfWidescreenSetBaseAspect(float aspect)
{
    if (aspect > 0.1f) {
        s_baseAspect.store(aspect, std::memory_order_relaxed);
    }
}

extern "C" float rfWidescreenGetBaseAspect(void)
{
    return s_baseAspect.load(std::memory_order_relaxed);
}

extern "C" void rfWidescreenSetMaxAspect(float aspect)
{
    s_maxAspect.store(aspect > 0.1f ? aspect : 0.0f, std::memory_order_relaxed);
}

extern "C" void rfWidescreenUpdate(void)
{
    const float base = s_baseAspect.load(std::memory_order_relaxed);

    if (!s_enabled.load(std::memory_order_relaxed)) {
        s_aspect.store(base, std::memory_order_relaxed);
        s_scale.store(1.0f, std::memory_order_relaxed);
        return;
    }

    const int w = rfRendererGetWindowWidth();
    const int h = rfRendererGetWindowHeight();

    float aspect = base;
    if (w > 0 && h > 0) {
        aspect = (float)w / (float)h;
    }
    if (aspect < base) {
        aspect = base;
    }
    const float maxAspect = s_maxAspect.load(std::memory_order_relaxed);
    if (maxAspect > 0.1f && aspect > maxAspect) {
        aspect = maxAspect;
    }

    s_aspect.store(aspect, std::memory_order_relaxed);
    s_scale.store(aspect / base, std::memory_order_relaxed);

    const float applied = s_appliedAspect.load(std::memory_order_relaxed);
    if (applied < aspect - 0.0001f || applied > aspect + 0.0001f) {
        s_appliedAspect.store(aspect, std::memory_order_relaxed);
        rfRendererSetGameAspectRatio(aspect);
    }
}

extern "C" float rfWidescreenGetAspect(void)
{
    return s_aspect.load(std::memory_order_relaxed);
}

extern "C" float rfWidescreenGetScale(void)
{
    if (!s_enabled.load(std::memory_order_relaxed)) {
        return 1.0f;
    }
    return s_scale.load(std::memory_order_relaxed);
}

extern "C" float rfWidescreenAdjustAspect(float baseAspect)
{
    return baseAspect * rfWidescreenGetScale();
}

extern "C" void rfWidescreenSetOrthoMode(int mode)
{
    s_orthoMode.store(mode, std::memory_order_relaxed);
}

extern "C" int rfWidescreenGetOrthoMode(void)
{
    return s_orthoMode.load(std::memory_order_relaxed);
}

extern "C" int rfWidescreenApplyOrtho(float mtx[4][4])
{
    if (!mtx) {
        return 0;
    }
    if (s_orthoMode.load(std::memory_order_relaxed) == RF_WIDESCREEN_ORTHO_FULL_WIDTH) {
        return 0;
    }
    const float scale = rfWidescreenGetScale();
    if (scale <= 1.0001f) {
        return 0;
    }
    const float inv = 1.0f / scale;
    mtx[0][0] *= inv;
    mtx[0][1] *= inv;
    mtx[0][2] *= inv;
    mtx[0][3] *= inv;
    return 1;
}

extern "C" int rfWidescreenApplyPerspective(float mtx[4][4])
{
    if (!mtx) {
        return 0;
    }
    const float scale = rfWidescreenGetScale();
    if (scale <= 1.0001f) {
        return 0;
    }
    const float inv = 1.0f / scale;
    mtx[0][0] *= inv;
    mtx[0][1] *= inv;
    mtx[0][2] *= inv;
    mtx[0][3] *= inv;
    return 1;
}
