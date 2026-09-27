#include "dolphin/ax.h"
#include "rainfall/audio/ax/ax_system.h"

extern "C" {

void AXRegisterCallback(AXCallback callback) {
    auto& system = rf::audio::ax::AudioSystem::instance();
    system.registerCallback(callback);
}

}
