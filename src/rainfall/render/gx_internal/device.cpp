#include "rainfall/render/gx_internal/device.hpp"

namespace rainfall::gx {

Device& GetDevice() {
    static Device device;
    return device;
}

void Device::SetGPUFrameData(gpu::FrameData* frame) {
    m_gpuFrameData = frame;
    m_frameEpoch++;
}

void Device::InitState() {
    state::init(&m_state);
    state::init(&m_submitState);
}

} // namespace rainfall::gx
