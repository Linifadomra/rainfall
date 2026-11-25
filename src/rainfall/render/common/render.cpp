#include "rainfall/render/rf/render.hpp"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/render/gx_internal/internal.h"
#if DEPTH_AWARE_REFRACTION
#include "rainfall/render/backend.h"
#include "rainfall/render/gx_internal/device.hpp"
#endif

namespace rainfall::render {

void setMirrored(bool val) {
    rfRendererSetMirrorMode(val);
}

bool isMirrored() {
    return rfRendererIsMirrorModeEnabled();
}

void setItem3DDrawMode(bool val) {
    rfGXSetItem3DDrawMode(val ? GX_TRUE : GX_FALSE);
}

bool isItem3DDrawMode() {
    return rfGXIsItem3DDrawMode() != GX_FALSE;
}

#if DEPTH_AWARE_REFRACTION
void setEfbCopyFallback(const void* dest, const void* fallbackDest) {
    rainfall::gx::SetEfbCopyFallback(dest, fallbackDest);
}

bool supportsDepthAwareRefraction() {
    return g_rfBackend && g_rfBackend->supportsDepthAwareRefraction();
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
#endif

} // namespace rainfall::render
