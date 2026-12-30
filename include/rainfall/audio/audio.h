#pragma once

#include "dolphin/types.h"

using PCPCMSourceFn = void (*)(void* user, s16* out, int numStereoFrames);

namespace rainfall::audio {
enum class BackendKind {
    None = 0,
    Sdl3 = 1,
    Nx = 2,
};
} // namespace rainfall::audio

struct PCASTPosition {
    u32  token;
    u32  sampleRate;
    u32  totalSamples;
    u64  playedSamples;
    char path[512];
};

namespace rainfall::audio {
enum class BackendChoice {
    Auto = 0,
    Sdl3 = 1,
    Nx = 2,
};
} // namespace rainfall::audio

#ifdef __cplusplus

class IRFAudioBackend {
public:
    rainfall::audio::BackendKind kind = rainfall::audio::BackendKind::None;
    const char*        name = nullptr;

    virtual ~IRFAudioBackend() = default;

    virtual int  submitPCM(const s16* samples, int numFrames, int channels, float volume, bool loop) = 0;
    virtual int  submitPCMPanned(const s16* samples, int numFrames, int channels, float volume, float pan, bool loop) = 0;
    virtual void setPCMPan(int handle, float pan) = 0;
    virtual int  getFreePCMStreams() = 0;
    virtual void stopPCM(int handle) = 0;
    virtual void setPCMVolume(int handle, float volume) = 0;
    virtual bool isPCMPlaying(int handle) = 0;
    virtual void stopAllPCM() = 0;

    virtual int  addPCMSource(PCPCMSourceFn callback, void* user) = 0;
    virtual void removePCMSource(int handle) = 0;
    virtual void setPCMSourceVolume(int handle, float volume) = 0;

    virtual int  getQueuedAudioFrames() = 0;
};

extern IRFAudioBackend* g_rfAudioBackend;

namespace rainfall::audio {

IRFAudioBackend* backendCreateSDL3();
IRFAudioBackend* backendCreateNX();

IRFAudioBackend* backendSelect(BackendChoice choice);

IRFAudioBackend& backend();

void mixerLock();

void mixerUnlock();

void shutdown();

void setMuted(bool muted);
bool isMuted();

} // namespace rainfall::audio

extern "C" {
#endif

int PC_SubmitPCM(const s16* samples, int numFrames, int channels, float volume, bool loop);

int PC_SubmitPCMPanned(const s16* samples, int numFrames, int channels, float volume, float pan, bool loop);

void PC_SetPCMPan(int handle, float pan);

int PC_GetFreePCMStreams();

void PC_StopPCM(int handle);

void PC_SetPCMVolume(int handle, float volume);

bool PC_IsPCMPlaying(int handle);

void PC_StopAllPCM();

void PC_DspPanic();

int PC_AddPCMSource(PCPCMSourceFn callback, void* user);

void PC_RemovePCMSource(int handle);

void PC_SetPCMSourceVolume(int handle, float volume);

int PC_GetQueuedAudioFrames();

bool PC_GetASTPosition(PCASTPosition* out);

bool PC_SeekAST(u32 token, u64 sample);

#ifdef __cplusplus
}
#endif
