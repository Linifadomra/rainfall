#pragma once
#ifndef RAINFALL_AUDIO_N3DS_AUDIO_H
#define RAINFALL_AUDIO_N3DS_AUDIO_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum RFN3DSAudioStatus : uint32_t {
    RF_N3DS_AUDIO_STOPPED = 0,
    RF_N3DS_AUDIO_READY   = 1,
    RF_N3DS_AUDIO_RUNNING = 2,
    RF_N3DS_AUDIO_PAUSED  = 3,
    RF_N3DS_AUDIO_FAILED  = 4,
};

enum RFN3DSAudioError : uint32_t {
    RF_N3DS_AUDIO_ERROR_NONE          = 0,
    RF_N3DS_AUDIO_ERROR_DSP_FIRM      = 1,
    RF_N3DS_AUDIO_ERROR_NDSP_INIT     = 2,
    RF_N3DS_AUDIO_ERROR_LINEAR_MEMORY = 3,
    RF_N3DS_AUDIO_ERROR_THREAD        = 4,
    RF_N3DS_AUDIO_ERROR_RATE          = 5,
    RF_N3DS_AUDIO_ERROR_BUFFER        = 6,
    RF_N3DS_AUDIO_ERROR_UNSUPPORTED   = 7,
};

struct RFN3DSAudioStats {
    uint32_t status;
    uint32_t lastError;
    uint32_t queueDepth;
    uint32_t queueHighWater;
    uint32_t underruns;
    uint32_t overruns;
    uint32_t activeVoices;
    uint32_t submittedBlocks;
    uint32_t completedBlocks;
    uint32_t decodeMicrosMax;
    uint32_t workerMicrosMax;

    uint32_t ndspDryPasses;
    uint32_t ndspFreeMax;
};

bool rfN3dsAudioInit(void);

bool rfN3dsAudioStart(void);

void rfN3dsAudioSetPaused(bool paused);

void rfN3dsAudioStop(void);

void rfN3dsAudioShutdown(void);

RFN3DSAudioStats rfN3dsAudioGetStats(void);

void rfN3dsAudioGetBusyMicros(uint32_t* workerMicros, uint32_t* producerMicros);

#ifdef __cplusplus
}
#endif

#endif
