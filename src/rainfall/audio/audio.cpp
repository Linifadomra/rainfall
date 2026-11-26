#include "rainfall/audio/audio.h"
#include "rainfall/log.h"

IRFAudioBackend* g_rfAudioBackend = nullptr;

#if defined(RAINFALL_SWITCH_BUILD)

IRFAudioBackend* rainfall::audio::backendSelect(RFAudioBackendChoice choice) {
    if (choice == RF_AUDIO_BACKEND_CHOICE_SDL3) {
        RF_ERROR("audio", "backend 'sdl3' is not built into this binary");
        return nullptr;
    }
    g_rfAudioBackend = rainfall::audio::backendCreateNX();
    return g_rfAudioBackend;
}

#else

IRFAudioBackend* rainfall::audio::backendSelect(RFAudioBackendChoice choice) {
    if (choice == RF_AUDIO_BACKEND_CHOICE_NX) {
        RF_ERROR("audio", "backend 'nx' is not built into this binary");
        return nullptr;
    }
    g_rfAudioBackend = rainfall::audio::backendCreateSDL3();
    return g_rfAudioBackend;
}

#endif

IRFAudioBackend& rainfall::audio::backend() {
    if (!g_rfAudioBackend) {
        rainfall::audio::backendSelect(RF_AUDIO_BACKEND_CHOICE_AUTO);
    }
    return *g_rfAudioBackend;
}
