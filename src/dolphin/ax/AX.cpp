#include "dolphin/ax.h"
#include "rainfall/audio/ax/ax_system.h"

extern "C" {

void AXInit(void) {
    rf::audio::ax::AudioSystem::instance().init();
}

void AXInitEx(u32 mode) {
    (void)mode;
    rf::audio::ax::AudioSystem::instance().init();
}

void AXQuit(void) {
    rf::audio::ax::AudioSystem::instance().quit();
}

void AXSetMode(u32 mode) {
    (void)mode;
}

u32 AXGetMode(void) {
    return 0;
}

void AXSetStepMode(u32 mode) {
    (void)mode;
}

}
