#pragma once
#ifndef RAINFALL_AUDIO_N3DS_AUDIO_CORE_H
#define RAINFALL_AUDIO_N3DS_AUDIO_CORE_H

#include "rainfall/audio/n3ds_audio.h"

#include <atomic>
#include <cstdint>

namespace rainfall::n3ds {

inline constexpr uint32_t kAudioBlockFrames = 560;
inline constexpr uint32_t kAudioQueueBlocks = 8;
inline constexpr uint32_t kAudioChannels    = 2;
inline constexpr uint32_t kPcmVoiceCount    = 8;

inline constexpr uint32_t kAudioBlockSamples = kAudioBlockFrames * kAudioChannels;

enum class AudioPopResult : uint8_t { Data, Silence };

class AudioBlockQueue {
public:
    AudioBlockQueue() noexcept { reset(); }

    AudioBlockQueue(const AudioBlockQueue&) = delete;
    AudioBlockQueue& operator=(const AudioBlockQueue&) = delete;

    void reset() noexcept;

    bool push(const int16_t* stereo, uint32_t frames) noexcept;

    AudioPopResult pop(int16_t* stereoOut, uint32_t frames) noexcept;

    uint32_t discard() noexcept;

    RFN3DSAudioStats stats(uint32_t status, uint32_t error, uint32_t activeVoices,
                           uint32_t decodeMicrosMax, uint32_t workerMicrosMax,
                           uint32_t ndspDryPasses = 0,
                           uint32_t ndspFreeMax = 0) const noexcept;

    uint32_t depth() const noexcept;

private:
    int16_t  m_blocks[kAudioQueueBlocks][kAudioBlockSamples];
    uint32_t m_blockFrames[kAudioQueueBlocks];

    std::atomic<uint32_t> m_writeIndex;
    std::atomic<uint32_t> m_readIndex;

    std::atomic<uint32_t> m_highWater;
    std::atomic<uint32_t> m_underruns;
    std::atomic<uint32_t> m_overruns;
    std::atomic<uint32_t> m_submitted;
    std::atomic<uint32_t> m_completed;
};

uint32_t sampleRateHz(uint32_t dolphinRateSelector) noexcept;

enum class PcmVoiceState : uint8_t {
    Free     = 0,
    Active   = 1,
    Stopping = 2,
    Retired  = 3,
};

class PcmVoiceBank {
public:
    static constexpr int kInvalidVoice = -1;

    PcmVoiceBank() noexcept = default;
    ~PcmVoiceBank();

    PcmVoiceBank(const PcmVoiceBank&) = delete;
    PcmVoiceBank& operator=(const PcmVoiceBank&) = delete;

    void reset() noexcept;

    int submit(const int16_t* samples, uint32_t frames, uint32_t channels,
               float volume, bool loop) noexcept;

    void stop(int handle) noexcept;
    void stopAll() noexcept;

    bool setVolume(int handle, float volume) noexcept;
    bool setPan(int handle, float pan) noexcept;
    bool isPlaying(int handle) const noexcept;
    uint32_t activeVoices() const noexcept;
    PcmVoiceState state(int handle) const noexcept;

    uint32_t liveBuffers() const noexcept;

    void mix(int16_t* stereoOut, uint32_t frames) noexcept;

    uint32_t reap() noexcept;

private:
    struct Voice {
        int16_t* samples = nullptr;
        uint32_t count   = 0;
        uint32_t pos     = 0;
        uint32_t channels = 2;
        bool     loop    = false;

        std::atomic<float> volume{1.0f};
        std::atomic<float> pan{0.5f};

        std::atomic<PcmVoiceState> state{PcmVoiceState::Free};
    };

    Voice m_voices[kPcmVoiceCount];
};

class AiClientState {
public:
    void reset() noexcept;

    void init() noexcept;

    void aiReset() noexcept;

    bool initialized() const noexcept;

    void setDmaEnabled(bool enabled) noexcept;
    bool dmaEnabled() const noexcept;

    void setDmaRegisters(uintptr_t startAddr, uint32_t length) noexcept;
    uintptr_t dmaStartAddr() const noexcept;
    uint32_t  dmaLength() const noexcept;

private:
    std::atomic<bool>      m_initialized{false};
    std::atomic<bool>      m_dmaEnabled{false};
    std::atomic<uintptr_t> m_dmaStartAddr{0};
    std::atomic<uint32_t>  m_dmaLength{0};
};

struct AudioDeviceOps {
    uint32_t (*acquire)(void* ctx)                 = nullptr;
    bool     (*startWorker)(void* ctx)             = nullptr;
    void     (*stopWorker)(void* ctx)              = nullptr;
    void     (*setDevicePaused)(void* ctx, bool paused) = nullptr;
    void     (*primeSilence)(void* ctx)            = nullptr;
    void     (*release)(void* ctx)                 = nullptr;
    void*    ctx                                   = nullptr;
};

class AudioLifecycle {
public:
    void bind(const AudioDeviceOps& ops, AudioBlockQueue* queue) noexcept;

    bool init() noexcept;
    bool start() noexcept;
    void setPaused(bool paused) noexcept;
    void stop() noexcept;
    void shutdown() noexcept;

    RFN3DSAudioStatus status() const noexcept;
    RFN3DSAudioError  lastError() const noexcept;

    bool acceptsProduction() const noexcept;

private:
    AudioDeviceOps   m_ops{};
    AudioBlockQueue* m_queue = nullptr;

    std::atomic<uint32_t> m_status{RF_N3DS_AUDIO_STOPPED};
    std::atomic<uint32_t> m_error{RF_N3DS_AUDIO_ERROR_NONE};

    std::atomic<bool> m_acquired{false};
};

}

#endif
