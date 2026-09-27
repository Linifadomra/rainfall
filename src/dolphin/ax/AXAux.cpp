#include "dolphin/ax.h"
#include "rainfall/audio/ax/ax_system.h"

extern "C" {

void AXRegisterAuxACallback(void (*callback)(void*, void*), void* context) {
    rf::audio::ax::AudioSystem::instance().registerAuxACallback(callback, context);
}

void AXRegisterAuxBCallback(void (*callback)(void*, void*), void* context) {
    rf::audio::ax::AudioSystem::instance().registerAuxBCallback(callback, context);
}

}
