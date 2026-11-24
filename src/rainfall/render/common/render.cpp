#include "rainfall/render/rf/render.hpp"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/render/gx_internal/internal.h"
#if EFB_FIXED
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

#if EFB_FIXED
void setEfbCopyFallback(const void* dest, const void* fallbackDest) {
    rfGXSetEfbCopyFallback(dest, fallbackDest);
}

bool supportsEfbBackgroundLayer() {
    return g_rfBackend && g_rfBackend->supportsEfbDepthRefraction();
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
