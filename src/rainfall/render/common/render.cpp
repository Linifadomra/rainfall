#include "rainfall/render/rf/render.hpp"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/gx_internal/device.hpp"
#include <atomic>

namespace rainfall::render {

void setMirrored(bool val) {
    rainfall::renderer::setMirrorMode(val);
}

bool isMirrored() {
    return rainfall::renderer::isMirrorModeEnabled();
}

void setItem3DDrawMode(bool val) {
    rainfall::gx::setItem3DDrawMode(val ? GX_TRUE : GX_FALSE);
}

bool isItem3DDrawMode() {
    return rainfall::gx::isItem3DDrawMode() != GX_FALSE;
}

void setEfbCopyFallback(const void* dest, const void* fallbackDest) {
    rainfall::gx::SetEfbCopyFallback(dest, fallbackDest);
}

static std::atomic<bool> s_depthAwareRefraction{false};

void setDepthAwareRefraction(bool enabled) {
    s_depthAwareRefraction.store(enabled, std::memory_order_release);
}

bool isDepthAwareRefractionEnabled() {
    return s_depthAwareRefraction.load(std::memory_order_acquire);
}

bool supportsDepthAwareRefraction() {
    return isDepthAwareRefractionEnabled() && g_rfBackend &&
           g_rfBackend->supportsDepthAwareRefraction();
}

void saveEfbColor() {
    rainfall::gx::GetDevice().EfbColorSnapshot(RF_EFB_COPY_KIND_SAVE_COLOR);
}

void restoreEfbColor() {
    rainfall::gx::GetDevice().EfbColorSnapshot(RF_EFB_COPY_KIND_RESTORE_COLOR);
}

void setForceNoDepthWrite(bool val) {
    rainfall::gx::GetDevice().SetForceNoDepthWrite(val);
}

} // namespace rainfall::render
