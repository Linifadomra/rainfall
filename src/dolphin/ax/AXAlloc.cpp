#include "dolphin/ax.h"
#include "rainfall/audio/ax/ax_system.h"

extern "C" {

AXVPB* AXAcquireVoice(u32 priority, void (*callback)(void*), u32 userContext) {
    return rf::audio::ax::AudioSystem::instance().acquireVoice(priority, callback, userContext);
}

void AXFreeVoice(AXVPB* voice) {
    rf::audio::ax::AudioSystem::instance().freeVoice(voice);
}

void AXSetVoicePriority(AXVPB* voice, u32 priority) {
    rf::audio::ax::AudioSystem::instance().setVoicePriority(voice, priority);
}

}
