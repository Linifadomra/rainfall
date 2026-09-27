#include "dolphin/ax.h"
#include "rainfall/audio/ax/ax_system.h"

extern "C" {

void AXInitProfile(AXPROFILE* profile, u32 maxProfiles) {
    rf::audio::ax::AudioSystem::instance().initProfile(profile, maxProfiles);
}

u32 AXGetProfile(void) {
    return rf::audio::ax::AudioSystem::instance().getProfile();
}

}
