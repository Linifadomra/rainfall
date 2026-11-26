#pragma once

#include "dolphin/types.h"

typedef void (*PCPCMSourceFn)(void* user, s16* out, int numStereoFrames);

typedef struct PCASTPosition {
    u32  token;
    u32  sampleRate;
    u64  playedSamples;
    char path[512];
} PCASTPosition;

typedef enum RFAudioBackendKind {
    RF_AUDIO_BACKEND_KIND_NONE = 0,
    RF_AUDIO_BACKEND_KIND_SDL3 = 1,
    RF_AUDIO_BACKEND_KIND_NX   = 2,
} RFAudioBackendKind;

typedef enum RFAudioBackendChoice {
    RF_AUDIO_BACKEND_CHOICE_AUTO = 0,
    RF_AUDIO_BACKEND_CHOICE_SDL3 = 1,
    RF_AUDIO_BACKEND_CHOICE_NX   = 2,
} RFAudioBackendChoice;

#ifdef __cplusplus

class IRFAudioBackend {
public:
    RFAudioBackendKind kind = RF_AUDIO_BACKEND_KIND_NONE;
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

IRFAudioBackend* rfAudioBackendCreate_SDL3();
IRFAudioBackend* rfAudioBackendCreate_NX();

IRFAudioBackend* rfAudioBackendSelect(RFAudioBackendChoice choice);

extern IRFAudioBackend* g_rfAudioBackend;

IRFAudioBackend& rfAudioBackend();

extern "C" {
#endif

int PC_SubmitPCM(const s16* samples, int numFrames, int channels, float volume, bool loop);

int PC_SubmitPCMPanned(const s16* samples, int numFrames, int channels, float volume, float pan, bool loop);

void PC_SetPCMPan(int handle, float pan);

int PC_GetFreePCMStreams(void);

void PC_StopPCM(int handle);

void PC_SetPCMVolume(int handle, float volume);

bool PC_IsPCMPlaying(int handle);

void PC_StopAllPCM(void);

void PC_DspPanic(void);

void rfAudioMixerLock(void);

void rfAudioMixerUnlock(void);

int PC_AddPCMSource(PCPCMSourceFn callback, void* user);

void PC_RemovePCMSource(int handle);

void PC_SetPCMSourceVolume(int handle, float volume);

int PC_GetQueuedAudioFrames(void);

bool PC_GetASTPosition(PCASTPosition* out);

#ifdef __cplusplus
}
#endif
