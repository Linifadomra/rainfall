#include "ax_frame_driver.h"
#include "ax_system.h"
#include "dolphin/ai.h"

namespace rf::audio::ax {

static void axDmaCallback() {
    AudioSystem::instance().frame();
}

void initFrameDriver() {
    AIRegisterDMACallback(axDmaCallback);
}

void quitFrameDriver() {
    AIRegisterDMACallback(nullptr);
}

} // namespace rf::audio::ax
