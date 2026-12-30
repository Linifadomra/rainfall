#include "rainfall/audio/audio_sdl_device.h"

#include "rainfall/log.h"

#include <atomic>
#include <cstdlib>
#include <cstring>

#if HAS_SDL3
#include <SDL3/SDL.h>
#endif

#if HAS_SDL3
namespace rainfall::audio {
static SDL_AudioStream* g_sdlDeviceStream = nullptr;
static SDL_Mutex* g_sdlDeviceLock = nullptr;
static int g_sdlDeviceChannels = 0;
static u32 g_sdlDeviceSampleRate = 0;
} // namespace rainfall::audio

#endif

namespace rainfall::audio {
static std::atomic<bool> g_sdlDeviceMuted{false};

#if HAS_SDL3
static SDL_Mutex* getOrCreateLock() {
    static SDL_Mutex* lock = SDL_CreateMutex();
    return lock;
}

static void closeLocked() {
    if (!g_sdlDeviceStream) return;
    SDL_FlushAudioStream(g_sdlDeviceStream);
    SDL_DestroyAudioStream(g_sdlDeviceStream);
    g_sdlDeviceStream = nullptr;
    g_sdlDeviceChannels = 0;
    g_sdlDeviceSampleRate = 0;
}
#endif
} // namespace rainfall::audio


bool rainfall::audio::sdlDeviceOpen(u32 sampleRate, int channels) {
#if HAS_SDL3
    g_sdlDeviceLock = getOrCreateLock();
    SDL_LockMutex(g_sdlDeviceLock);

    if (g_sdlDeviceStream) {
        if (g_sdlDeviceSampleRate == sampleRate && g_sdlDeviceChannels == channels) {
            SDL_UnlockMutex(g_sdlDeviceLock);
            return true;
        }
        rainfall::logging::warn("audio", "audio::sDLDeviceOpen: reopening with mismatched settings (had %uHz/%dch, now %uHz/%dch)",
            g_sdlDeviceSampleRate, g_sdlDeviceChannels, sampleRate, channels);
        closeLocked();
    }

    if (!SDL_WasInit(SDL_INIT_AUDIO)) {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            rainfall::logging::error("audio", "SDL_InitSubSystem(AUDIO) failed: %s", SDL_GetError());
            SDL_UnlockMutex(g_sdlDeviceLock);
            return false;
        }
    }

    SDL_AudioSpec spec = {};
    spec.format = SDL_AUDIO_S16LE;
    spec.channels = channels;
    spec.freq = (int)sampleRate;

    SDL_AudioStream* stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!stream) {
        rainfall::logging::error("audio", "SDL_OpenAudioDeviceStream failed: %s", SDL_GetError());
        SDL_UnlockMutex(g_sdlDeviceLock);
        return false;
    }

    if (g_sdlDeviceMuted.load(std::memory_order_acquire)) {
        if (!SDL_SetAudioStreamGain(stream, 0.0f)) {
            rainfall::logging::error("audio", "SDL_SetAudioStreamGain failed: %s", SDL_GetError());
            SDL_DestroyAudioStream(stream);
            SDL_UnlockMutex(g_sdlDeviceLock);
            return false;
        }
    }

    if (!SDL_ResumeAudioStreamDevice(stream)) {
        rainfall::logging::error("audio", "SDL_ResumeAudioStreamDevice failed: %s", SDL_GetError());
        SDL_DestroyAudioStream(stream);
        SDL_UnlockMutex(g_sdlDeviceLock);
        return false;
    }

    g_sdlDeviceStream = stream;
    g_sdlDeviceChannels = channels;
    g_sdlDeviceSampleRate = sampleRate;
    SDL_UnlockMutex(g_sdlDeviceLock);
    return true;
#else
    (void)sampleRate;
    (void)channels;
    rainfall::logging::error("audio", "audio::sDLDeviceOpen: built without SDL3 support");
    return false;
#endif
}

void rainfall::audio::sdlDeviceClose() {
#if HAS_SDL3
    if (!g_sdlDeviceLock) return;
    SDL_LockMutex(g_sdlDeviceLock);
    closeLocked();
    SDL_UnlockMutex(g_sdlDeviceLock);
#endif
}

bool rainfall::audio::sdlDeviceIsOpen() {
#if HAS_SDL3
    if (!g_sdlDeviceLock) return false;
    SDL_LockMutex(g_sdlDeviceLock);
    bool open = g_sdlDeviceStream != nullptr;
    SDL_UnlockMutex(g_sdlDeviceLock);
    return open;
#else
    return false;
#endif
}

bool rainfall::audio::sdlDevicePush(const s16* interleaved, int numFrames) {
#if HAS_SDL3
    if (!interleaved || numFrames <= 0) return false;
    if (!g_sdlDeviceLock) {
        rainfall::logging::error("audio", "audio::sDLDevicePush: device not open");
        return false;
    }

    SDL_LockMutex(g_sdlDeviceLock);
    if (!g_sdlDeviceStream) {
        SDL_UnlockMutex(g_sdlDeviceLock);
        rainfall::logging::error("audio", "audio::sDLDevicePush: device not open");
        return false;
    }
    int bytes = numFrames * g_sdlDeviceChannels * (int)sizeof(s16);
    bool ok = SDL_PutAudioStreamData(g_sdlDeviceStream, interleaved, bytes);
    if (!ok) {
        rainfall::logging::error("audio", "SDL_PutAudioStreamData failed: %s", SDL_GetError());
    }
    SDL_UnlockMutex(g_sdlDeviceLock);
    return ok;
#else
    (void)interleaved;
    (void)numFrames;
    return false;
#endif
}

int rainfall::audio::sdlDeviceGetQueuedFrames() {
#if HAS_SDL3
    if (!g_sdlDeviceLock) return 0;
    SDL_LockMutex(g_sdlDeviceLock);
    if (!g_sdlDeviceStream) {
        SDL_UnlockMutex(g_sdlDeviceLock);
        return 0;
    }
    int queued = SDL_GetAudioStreamQueued(g_sdlDeviceStream);
    int channels = g_sdlDeviceChannels;
    SDL_UnlockMutex(g_sdlDeviceLock);
    if (queued < 0) {
        rainfall::logging::error("audio", "SDL_GetAudioStreamQueued failed: %s", SDL_GetError());
        return 0;
    }
    if (channels <= 0) return 0;
    return queued / (channels * (int)sizeof(s16));
#else
    return 0;
#endif
}

bool rainfall::audio::sdlDeviceClear() {
#if HAS_SDL3
    if (!g_sdlDeviceLock) {
        rainfall::logging::error("audio", "audio::sDLDeviceClear: device not open");
        return false;
    }
    SDL_LockMutex(g_sdlDeviceLock);
    if (!g_sdlDeviceStream) {
        SDL_UnlockMutex(g_sdlDeviceLock);
        rainfall::logging::error("audio", "audio::sDLDeviceClear: device not open");
        return false;
    }
    bool ok = SDL_ClearAudioStream(g_sdlDeviceStream);
    if (!ok) {
        rainfall::logging::error("audio", "SDL_ClearAudioStream failed: %s", SDL_GetError());
    }
    SDL_UnlockMutex(g_sdlDeviceLock);
    return ok;
#else
    return false;
#endif
}

bool rainfall::audio::sdlDeviceDrain(u32 timeoutMs) {
#if HAS_SDL3
    if (!g_sdlDeviceLock) {
        rainfall::logging::error("audio", "audio::sDLDeviceDrain: device not open");
        return false;
    }

    SDL_LockMutex(g_sdlDeviceLock);
    if (!g_sdlDeviceStream) {
        SDL_UnlockMutex(g_sdlDeviceLock);
        rainfall::logging::error("audio", "audio::sDLDeviceDrain: device not open");
        return false;
    }
    if (!SDL_FlushAudioStream(g_sdlDeviceStream)) {
        rainfall::logging::error("audio", "SDL_FlushAudioStream failed: %s", SDL_GetError());
        SDL_UnlockMutex(g_sdlDeviceLock);
        return false;
    }

    Uint64 deadlineNs = SDL_GetPerformanceCounter() +
        (Uint64)timeoutMs * (SDL_GetPerformanceFrequency() / 1000);

    for (;;) {
        if (!g_sdlDeviceStream) {
            SDL_UnlockMutex(g_sdlDeviceLock);
            rainfall::logging::error("audio", "audio::sDLDeviceDrain: device closed while draining");
            return false;
        }
        int queued = SDL_GetAudioStreamQueued(g_sdlDeviceStream);
        if (queued < 0) {
            SDL_UnlockMutex(g_sdlDeviceLock);
            rainfall::logging::error("audio", "SDL_GetAudioStreamQueued failed: %s", SDL_GetError());
            return false;
        }
        if (queued == 0) {
            SDL_UnlockMutex(g_sdlDeviceLock);
            return true;
        }
        if (SDL_GetPerformanceCounter() >= deadlineNs) {
            SDL_UnlockMutex(g_sdlDeviceLock);
            rainfall::logging::error("audio", "audio::sDLDeviceDrain: timed out with %d bytes still queued", queued);
            return false;
        }
        SDL_UnlockMutex(g_sdlDeviceLock);
        SDL_Delay(1);
        SDL_LockMutex(g_sdlDeviceLock);
    }
#else
    (void)timeoutMs;
    return false;
#endif
}

bool rainfall::audio::sdlDevicePause() {
#if HAS_SDL3
    if (!g_sdlDeviceLock) {
        rainfall::logging::error("audio", "audio::sDLDevicePause: device not open");
        return false;
    }
    SDL_LockMutex(g_sdlDeviceLock);
    if (!g_sdlDeviceStream) {
        SDL_UnlockMutex(g_sdlDeviceLock);
        rainfall::logging::error("audio", "audio::sDLDevicePause: device not open");
        return false;
    }
    bool ok = SDL_PauseAudioStreamDevice(g_sdlDeviceStream);
    if (!ok) {
        rainfall::logging::error("audio", "SDL_PauseAudioStreamDevice failed: %s", SDL_GetError());
    }
    SDL_UnlockMutex(g_sdlDeviceLock);
    return ok;
#else
    return false;
#endif
}

bool rainfall::audio::sdlDeviceResume() {
#if HAS_SDL3
    if (!g_sdlDeviceLock) {
        rainfall::logging::error("audio", "audio::sDLDeviceResume: device not open");
        return false;
    }
    SDL_LockMutex(g_sdlDeviceLock);
    if (!g_sdlDeviceStream) {
        SDL_UnlockMutex(g_sdlDeviceLock);
        rainfall::logging::error("audio", "audio::sDLDeviceResume: device not open");
        return false;
    }
    bool ok = SDL_ResumeAudioStreamDevice(g_sdlDeviceStream);
    if (!ok) {
        rainfall::logging::error("audio", "SDL_ResumeAudioStreamDevice failed: %s", SDL_GetError());
    }
    SDL_UnlockMutex(g_sdlDeviceLock);
    return ok;
#else
    return false;
#endif
}

bool rainfall::audio::sdlDeviceSetMuted(bool muted) {
#if HAS_SDL3
    SDL_Mutex* lock = getOrCreateLock();
    SDL_LockMutex(lock);
    g_sdlDeviceMuted.store(muted, std::memory_order_release);
    bool ok = true;
    if (g_sdlDeviceStream) {
        ok = SDL_SetAudioStreamGain(g_sdlDeviceStream, muted ? 0.0f : 1.0f);
        if (!ok) {
            rainfall::logging::error("audio", "SDL_SetAudioStreamGain failed: %s", SDL_GetError());
        }
    }
    SDL_UnlockMutex(lock);
    return ok;
#else
    g_sdlDeviceMuted.store(muted, std::memory_order_release);
    return true;
#endif
}

bool rainfall::audio::sdlDeviceGetMuted() {
    return g_sdlDeviceMuted.load(std::memory_order_acquire);
}
