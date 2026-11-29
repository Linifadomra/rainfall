#include "rainfall/audio/audio.h"
#include "rainfall/log.h"

IRFAudioBackend* g_rfAudioBackend = nullptr;

#if defined(RAINFALL_SWITCH_BUILD)

IRFAudioBackend* rainfall::audio::backendSelect(rainfall::audio::BackendChoice choice) {
    if (choice == rainfall::audio::BackendChoice::Sdl3) {
        rainfall::logging::error("audio", "backend 'sdl3' is not built into this binary");
        return nullptr;
    }
    g_rfAudioBackend = rainfall::audio::backendCreateNX();
    return g_rfAudioBackend;
}

#else

IRFAudioBackend* rainfall::audio::backendSelect(rainfall::audio::BackendChoice choice) {
    if (choice == rainfall::audio::BackendChoice::Nx) {
        rainfall::logging::error("audio", "backend 'nx' is not built into this binary");
        return nullptr;
    }
    g_rfAudioBackend = rainfall::audio::backendCreateSDL3();
    return g_rfAudioBackend;
}

#endif

IRFAudioBackend& rainfall::audio::backend() {
    if (!g_rfAudioBackend) {
        rainfall::audio::backendSelect(rainfall::audio::BackendChoice::Auto);
    }
    return *g_rfAudioBackend;
}
