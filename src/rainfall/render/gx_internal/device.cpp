#include "rainfall/render/gx_internal/device.hpp"

namespace rainfall::gx {

constinit Device g_device;

void Device::SetGPUFrameData(RFGPUFrameData* frame) {
    m_gpuFrameData = frame;
    m_frameEpoch++;
}

void Device::InitState() {
    state::init(&m_state);
    state::init(&m_submitState);
}

} // namespace rainfall::gx
