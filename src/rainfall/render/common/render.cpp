#include "rainfall/render/rf/render.hpp"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/render/gx_internal/internal.h"

namespace rainfall::render {

void setMirrored(bool val) {
    rainfall::renderer::setMirrorMode(val);
}

bool isMirrored() {
    return rainfall::renderer::isMirrorModeEnabled();
}

void setItem3DDrawMode(bool val) {
    rfGXSetItem3DDrawMode(val ? GX_TRUE : GX_FALSE);
}

bool isItem3DDrawMode() {
    return rfGXIsItem3DDrawMode() != GX_FALSE;
}

} // namespace rainfall::render
