#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/render/backend.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/rf/renderer.h"

namespace rainfall::gx {

void Device::GetRenderState(RFGPURenderState* out) {
    out->blendMode = (u8)m_submitState.blend.mode;
    out->srcFactor = (u8)m_submitState.blend.srcFactor;
    out->dstFactor = (u8)m_submitState.blend.dstFactor;
    out->logicOp = (u8)m_submitState.blend.logicOp;
    out->depthTest = m_submitState.zMode.enable ? 1 : 0;
    out->depthFunc = (u8)m_submitState.zMode.func;
    out->depthWrite = m_submitState.zMode.updateEnable ? 1 : 0;

    u8 cullMode = (u8)m_submitState.cullMode;
    if (rfRendererIsMirrorModeEnabled()) {
        // Mirroring reverses winding order, so FRONT/BACK culling must swap for flipped draws.
        bool isFlipped = IsItem3DDrawMode();
        if (m_submitState.projType == GX_ORTHOGRAPHIC && !m_submitState.zMode.enable) {
            if (m_submitState.projection[0][0] < 0.1f && m_submitState.projection[0][3] < -0.1f) {
                isFlipped = true;
            }
        }

        if (isFlipped) {
            if (cullMode == 1) cullMode = 2;
            else if (cullMode == 2) cullMode = 1;
        }
    }
    out->cullMode = cullMode;

    out->colorWrite = m_submitState.colorUpdate ? 1 : 0;
    const bool dstAlphaOverride = state::dstAlphaOverrideActive(&m_submitState);
    const bool keepTevAlpha = m_submitState.dstAlphaEnabled && !dstAlphaOverride;
    out->alphaWrite = (m_submitState.alphaUpdate && !keepTevAlpha) ? 1 : 0;
    out->dstAlphaEnabled = dstAlphaOverride ? 1 : 0;
    out->depthClip = (m_submitState.clipMode == GX_CLIP_ENABLE) ? 1 : 0;
    out->depthSlope = m_submitState.depthSlope;
    out->depthUnits = m_submitState.depthUnits;
}

} // namespace rainfall::gx
