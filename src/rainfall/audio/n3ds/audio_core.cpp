#include "rainfall/audio/n3ds/audio_core.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>

namespace rainfall::n3ds {

namespace {

static_assert(std::atomic<uint32_t>::is_always_lock_free,
              "the CTR toolchain must provide lock-free 32-bit atomics");
static_assert(std::atomic<PcmVoiceState>::is_always_lock_free,
              "the CTR toolchain must provide lock-free voice-state atomics");
static_assert(std::atomic<float>::is_always_lock_free,
              "voice volume crosses threads and must not take a lock to read");
static_assert(std::atomic<bool>::is_always_lock_free,
              "the CTR toolchain must provide lock-free bool atomics");

int16_t saturate(int32_t v) noexcept {
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return static_cast<int16_t>(v);
}

}

void AudioBlockQueue::reset() noexcept {
    m_writeIndex.store(0, std::memory_order_relaxed);
    m_readIndex.store(0, std::memory_order_relaxed);
    m_highWater.store(0, std::memory_order_relaxed);
    m_underruns.store(0, std::memory_order_relaxed);
    m_overruns.store(0, std::memory_order_relaxed);
    m_submitted.store(0, std::memory_order_relaxed);
    m_completed.store(0, std::memory_order_relaxed);
    for (uint32_t i = 0; i < kAudioQueueBlocks; i++) {
        m_blockFrames[i] = 0;
    }
    std::memset(m_blocks, 0, sizeof(m_blocks));
}

uint32_t AudioBlockQueue::depth() const noexcept {
    const uint32_t w = m_writeIndex.load(std::memory_order_acquire);
    const uint32_t r = m_readIndex.load(std::memory_order_acquire);
    return w - r;
}

bool AudioBlockQueue::push(const int16_t* stereo, uint32_t frames) noexcept {
    if (stereo == nullptr || frames == 0 || frames > kAudioBlockFrames) {
        return false;
    }

    const uint32_t w = m_writeIndex.load(std::memory_order_relaxed);
    const uint32_t r = m_readIndex.load(std::memory_order_acquire);
    if (w - r >= kAudioQueueBlocks) {
        m_overruns.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    const uint32_t slot = w % kAudioQueueBlocks;
    const uint32_t samples = frames * kAudioChannels;
    std::memcpy(m_blocks[slot], stereo, samples * sizeof(int16_t));
    if (samples < kAudioBlockSamples) {
        std::memset(m_blocks[slot] + samples, 0,
                    (kAudioBlockSamples - samples) * sizeof(int16_t));
    }
    m_blockFrames[slot] = frames;

    m_writeIndex.store(w + 1, std::memory_order_release);
    m_submitted.fetch_add(1, std::memory_order_relaxed);

    const uint32_t newDepth = (w + 1) - r;
    uint32_t high = m_highWater.load(std::memory_order_relaxed);
    while (newDepth > high &&
           !m_highWater.compare_exchange_weak(high, newDepth,
                                              std::memory_order_relaxed,
                                              std::memory_order_relaxed)) {
    }
    return true;
}

AudioPopResult AudioBlockQueue::pop(int16_t* stereoOut, uint32_t frames) noexcept {
    if (stereoOut == nullptr || frames == 0 || frames > kAudioBlockFrames) {
        return AudioPopResult::Silence;
    }

    const uint32_t samples = frames * kAudioChannels;
    const uint32_t r = m_readIndex.load(std::memory_order_relaxed);
    const uint32_t w = m_writeIndex.load(std::memory_order_acquire);

    if (w == r) {
        std::memset(stereoOut, 0, samples * sizeof(int16_t));
        m_underruns.fetch_add(1, std::memory_order_relaxed);
        return AudioPopResult::Silence;
    }

    const uint32_t slot = r % kAudioQueueBlocks;
    const uint32_t blockSamples = m_blockFrames[slot] * kAudioChannels;
    const uint32_t copy = blockSamples < samples ? blockSamples : samples;
    std::memcpy(stereoOut, m_blocks[slot], copy * sizeof(int16_t));
    if (copy < samples) {
        std::memset(stereoOut + copy, 0, (samples - copy) * sizeof(int16_t));
    }

    m_readIndex.store(r + 1, std::memory_order_release);
    m_completed.fetch_add(1, std::memory_order_relaxed);
    return AudioPopResult::Data;
}

uint32_t AudioBlockQueue::discard() noexcept {
    const uint32_t w = m_writeIndex.load(std::memory_order_acquire);
    const uint32_t r = m_readIndex.load(std::memory_order_relaxed);
    const uint32_t dropped = w - r;
    m_readIndex.store(w, std::memory_order_release);
    return dropped;
}

RFN3DSAudioStats AudioBlockQueue::stats(uint32_t status, uint32_t error,
                                        uint32_t activeVoices,
                                        uint32_t decodeMicrosMax,
                                        uint32_t workerMicrosMax,
                                        uint32_t ndspDryPasses,
                                        uint32_t ndspFreeMax) const noexcept {
    RFN3DSAudioStats s{};
    s.status          = status;
    s.lastError       = error;
    s.queueDepth      = depth();
    s.queueHighWater  = m_highWater.load(std::memory_order_relaxed);
    s.underruns       = m_underruns.load(std::memory_order_relaxed);
    s.overruns        = m_overruns.load(std::memory_order_relaxed);
    s.activeVoices    = activeVoices;
    s.submittedBlocks = m_submitted.load(std::memory_order_relaxed);
    s.completedBlocks = m_completed.load(std::memory_order_relaxed);
    s.decodeMicrosMax = decodeMicrosMax;
    s.workerMicrosMax = workerMicrosMax;
    s.ndspDryPasses   = ndspDryPasses;
    s.ndspFreeMax     = ndspFreeMax;
    return s;
}

uint32_t sampleRateHz(uint32_t dolphinRateSelector) noexcept {
    switch (dolphinRateSelector) {
        case 0: return 32000;
        case 1: return 48000;
        default: return 0;
    }
}

PcmVoiceBank::~PcmVoiceBank() { reset(); }

void PcmVoiceBank::reset() noexcept {
    for (Voice& v : m_voices) {
        delete[] v.samples;
        v.samples  = nullptr;
        v.count    = 0;
        v.pos      = 0;
        v.volume.store(1.0f, std::memory_order_relaxed);
        v.pan.store(0.5f, std::memory_order_relaxed);
        v.channels = 2;
        v.loop     = false;
        v.state.store(PcmVoiceState::Free, std::memory_order_release);
    }
}

int PcmVoiceBank::submit(const int16_t* samples, uint32_t frames,
                         uint32_t channels, float volume, bool loop) noexcept {
    reap();

    if (samples == nullptr || frames == 0) return kInvalidVoice;
    if (channels != 1 && channels != 2) return kInvalidVoice;
    if (!std::isfinite(volume)) return kInvalidVoice;

    constexpr uint32_t kMaxU32 = std::numeric_limits<uint32_t>::max();
    if (frames > kMaxU32 / channels) return kInvalidVoice;
    const uint32_t count = frames * channels;
    if (count > kMaxU32 / static_cast<uint32_t>(sizeof(int16_t))) {
        return kInvalidVoice;
    }

    for (uint32_t i = 0; i < kPcmVoiceCount; i++) {
        Voice& v = m_voices[i];
        if (v.state.load(std::memory_order_acquire) != PcmVoiceState::Free) {
            continue;
        }

        int16_t* copy = new (std::nothrow) int16_t[count];
        if (copy == nullptr) return kInvalidVoice;
        std::memcpy(copy, samples, count * sizeof(int16_t));

        v.samples  = copy;
        v.count    = count;
        v.pos      = 0;
        v.volume.store(volume, std::memory_order_relaxed);
        v.pan.store(0.5f, std::memory_order_relaxed);
        v.channels = channels;
        v.loop     = loop;
        v.state.store(PcmVoiceState::Active, std::memory_order_release);
        return static_cast<int>(i);
    }
    return kInvalidVoice;
}

void PcmVoiceBank::stop(int handle) noexcept {
    if (handle < 0 || handle >= static_cast<int>(kPcmVoiceCount)) return;
    Voice& v = m_voices[handle];
    PcmVoiceState expected = PcmVoiceState::Active;
    v.state.compare_exchange_strong(expected, PcmVoiceState::Stopping,
                                    std::memory_order_acq_rel,
                                    std::memory_order_relaxed);
}

void PcmVoiceBank::stopAll() noexcept {
    for (uint32_t i = 0; i < kPcmVoiceCount; i++) {
        stop(static_cast<int>(i));
    }
}

bool PcmVoiceBank::setVolume(int handle, float volume) noexcept {
    if (handle < 0 || handle >= static_cast<int>(kPcmVoiceCount)) return false;
    if (!std::isfinite(volume)) return false;
    Voice& v = m_voices[handle];
    if (v.state.load(std::memory_order_acquire) != PcmVoiceState::Active) {
        return false;
    }
    v.volume.store(volume, std::memory_order_relaxed);
    return true;
}

bool PcmVoiceBank::setPan(int handle, float pan) noexcept {
    if (handle < 0 || handle >= static_cast<int>(kPcmVoiceCount)) return false;
    if (!std::isfinite(pan)) return false;
    if (pan < 0.0f) pan = 0.0f;
    if (pan > 1.0f) pan = 1.0f;
    Voice& v = m_voices[handle];
    if (v.state.load(std::memory_order_acquire) != PcmVoiceState::Active) {
        return false;
    }
    v.pan.store(pan, std::memory_order_relaxed);
    return true;
}

bool PcmVoiceBank::isPlaying(int handle) const noexcept {
    if (handle < 0 || handle >= static_cast<int>(kPcmVoiceCount)) return false;
    return m_voices[handle].state.load(std::memory_order_acquire) ==
           PcmVoiceState::Active;
}

PcmVoiceState PcmVoiceBank::state(int handle) const noexcept {
    if (handle < 0 || handle >= static_cast<int>(kPcmVoiceCount)) {
        return PcmVoiceState::Free;
    }
    return m_voices[handle].state.load(std::memory_order_acquire);
}

uint32_t PcmVoiceBank::activeVoices() const noexcept {
    uint32_t n = 0;
    for (const Voice& v : m_voices) {
        const PcmVoiceState s = v.state.load(std::memory_order_acquire);
        if (s == PcmVoiceState::Active || s == PcmVoiceState::Stopping) n++;
    }
    return n;
}

uint32_t PcmVoiceBank::liveBuffers() const noexcept {
    uint32_t n = 0;
    for (const Voice& v : m_voices) {
        if (v.samples != nullptr) n++;
    }
    return n;
}

void PcmVoiceBank::mix(int16_t* stereoOut, uint32_t frames) noexcept {
    if (stereoOut == nullptr || frames == 0) return;

    for (Voice& v : m_voices) {
        const PcmVoiceState s = v.state.load(std::memory_order_acquire);

        if (s == PcmVoiceState::Stopping) {
            v.state.store(PcmVoiceState::Retired, std::memory_order_release);
            continue;
        }
        if (s != PcmVoiceState::Active || v.samples == nullptr) continue;

        const uint32_t step = v.channels;
        const float volume = v.volume.load(std::memory_order_relaxed);
        const float pan = v.pan.load(std::memory_order_relaxed);
        const float gainL = std::min(1.0f, std::sqrt(2.0f * (1.0f - pan)));
        const float gainR = std::min(1.0f, std::sqrt(2.0f * pan));
        bool exhausted = false;

        for (uint32_t f = 0; f < frames; f++) {
            if (v.pos + step > v.count) {
                if (!v.loop) { exhausted = true; break; }
                v.pos = 0;
                if (v.pos + step > v.count) { exhausted = true; break; }
            }

            int32_t left;
            int32_t right;
            if (step == 1) {
                const float mono = v.samples[v.pos] * volume;
                left = static_cast<int32_t>(mono * gainL);
                right = static_cast<int32_t>(mono * gainR);
            } else {
                left = static_cast<int32_t>(v.samples[v.pos] * volume * gainL);
                right = static_cast<int32_t>(v.samples[v.pos + 1] * volume * gainR);
            }
            v.pos += step;

            const uint32_t o = f * kAudioChannels;
            stereoOut[o]     = saturate(stereoOut[o] + left);
            stereoOut[o + 1] = saturate(stereoOut[o + 1] + right);
        }

        if (exhausted || (!v.loop && v.pos >= v.count)) {
            v.state.store(PcmVoiceState::Retired, std::memory_order_release);
        }
    }
}

uint32_t PcmVoiceBank::reap() noexcept {
    uint32_t reclaimed = 0;
    for (Voice& v : m_voices) {
        if (v.state.load(std::memory_order_acquire) != PcmVoiceState::Retired) {
            continue;
        }
        delete[] v.samples;
        v.samples  = nullptr;
        v.count    = 0;
        v.pos      = 0;
        v.volume.store(1.0f, std::memory_order_relaxed);
        v.pan.store(0.5f, std::memory_order_relaxed);
        v.channels = 2;
        v.loop     = false;
        v.state.store(PcmVoiceState::Free, std::memory_order_release);
        reclaimed++;
    }
    return reclaimed;
}

void AiClientState::reset() noexcept {
    m_initialized.store(false, std::memory_order_release);
    m_dmaEnabled.store(false, std::memory_order_release);
    m_dmaStartAddr.store(0, std::memory_order_relaxed);
    m_dmaLength.store(0, std::memory_order_relaxed);
}

void AiClientState::init() noexcept {
    m_initialized.store(true, std::memory_order_release);
}

void AiClientState::aiReset() noexcept {
    m_initialized.store(false, std::memory_order_release);
    m_dmaEnabled.store(false, std::memory_order_release);
    m_dmaStartAddr.store(0, std::memory_order_relaxed);
    m_dmaLength.store(0, std::memory_order_relaxed);
}

bool AiClientState::initialized() const noexcept {
    return m_initialized.load(std::memory_order_acquire);
}

void AiClientState::setDmaEnabled(bool enabled) noexcept {
    m_dmaEnabled.store(enabled, std::memory_order_release);
}

bool AiClientState::dmaEnabled() const noexcept {
    return m_dmaEnabled.load(std::memory_order_acquire);
}

void AiClientState::setDmaRegisters(uintptr_t startAddr, uint32_t length) noexcept {
    m_dmaStartAddr.store(startAddr, std::memory_order_relaxed);
    m_dmaLength.store(length, std::memory_order_relaxed);
}

uintptr_t AiClientState::dmaStartAddr() const noexcept {
    return m_dmaStartAddr.load(std::memory_order_relaxed);
}

uint32_t AiClientState::dmaLength() const noexcept {
    return m_dmaLength.load(std::memory_order_relaxed);
}

void AudioLifecycle::bind(const AudioDeviceOps& ops,
                          AudioBlockQueue* queue) noexcept {
    m_ops = ops;
    m_queue = queue;
}

RFN3DSAudioStatus AudioLifecycle::status() const noexcept {
    return static_cast<RFN3DSAudioStatus>(m_status.load(std::memory_order_acquire));
}

RFN3DSAudioError AudioLifecycle::lastError() const noexcept {
    return static_cast<RFN3DSAudioError>(m_error.load(std::memory_order_acquire));
}

bool AudioLifecycle::acceptsProduction() const noexcept {
    return m_status.load(std::memory_order_acquire) == RF_N3DS_AUDIO_RUNNING;
}

bool AudioLifecycle::init() noexcept {
    const uint32_t s = m_status.load(std::memory_order_acquire);
    if (s == RF_N3DS_AUDIO_READY || s == RF_N3DS_AUDIO_RUNNING ||
        s == RF_N3DS_AUDIO_PAUSED) {
        return true;
    }
    if (s == RF_N3DS_AUDIO_FAILED) return false;

    if (m_ops.acquire == nullptr) {
        m_error.store(RF_N3DS_AUDIO_ERROR_NDSP_INIT, std::memory_order_relaxed);
        m_status.store(RF_N3DS_AUDIO_FAILED, std::memory_order_release);
        return false;
    }

    const uint32_t err = m_ops.acquire(m_ops.ctx);
    if (err != RF_N3DS_AUDIO_ERROR_NONE) {
        m_error.store(err, std::memory_order_relaxed);
        m_status.store(RF_N3DS_AUDIO_FAILED, std::memory_order_release);
        return false;
    }

    if (m_queue) m_queue->reset();
    m_acquired.store(true, std::memory_order_release);
    m_error.store(RF_N3DS_AUDIO_ERROR_NONE, std::memory_order_relaxed);
    m_status.store(RF_N3DS_AUDIO_READY, std::memory_order_release);
    return true;
}

bool AudioLifecycle::start() noexcept {
    const uint32_t s = m_status.load(std::memory_order_acquire);
    if (s == RF_N3DS_AUDIO_RUNNING) return true;
    if (s == RF_N3DS_AUDIO_PAUSED) {
        setPaused(false);
        return m_status.load(std::memory_order_acquire) == RF_N3DS_AUDIO_RUNNING;
    }
    if (s != RF_N3DS_AUDIO_READY) return false;

    if (m_ops.startWorker == nullptr || !m_ops.startWorker(m_ops.ctx)) {
        m_error.store(RF_N3DS_AUDIO_ERROR_THREAD, std::memory_order_relaxed);
        m_status.store(RF_N3DS_AUDIO_FAILED, std::memory_order_release);
        return false;
    }
    m_status.store(RF_N3DS_AUDIO_RUNNING, std::memory_order_release);
    return true;
}

void AudioLifecycle::setPaused(bool paused) noexcept {
    const uint32_t s = m_status.load(std::memory_order_acquire);

    if (paused) {
        if (s != RF_N3DS_AUDIO_RUNNING) return;
        m_status.store(RF_N3DS_AUDIO_PAUSED, std::memory_order_release);
        if (m_ops.setDevicePaused) m_ops.setDevicePaused(m_ops.ctx, true);
        return;
    }

    if (s != RF_N3DS_AUDIO_PAUSED) return;

    if (m_queue) m_queue->discard();
    if (m_ops.primeSilence) m_ops.primeSilence(m_ops.ctx);
    if (m_ops.setDevicePaused) m_ops.setDevicePaused(m_ops.ctx, false);
    m_status.store(RF_N3DS_AUDIO_RUNNING, std::memory_order_release);
}

void AudioLifecycle::stop() noexcept {
    const uint32_t s = m_status.load(std::memory_order_acquire);
    if (s != RF_N3DS_AUDIO_RUNNING && s != RF_N3DS_AUDIO_PAUSED) return;

    m_status.store(RF_N3DS_AUDIO_READY, std::memory_order_release);
    if (m_ops.stopWorker) m_ops.stopWorker(m_ops.ctx);
    if (m_queue) m_queue->discard();
}

void AudioLifecycle::shutdown() noexcept {
    const uint32_t s = m_status.load(std::memory_order_acquire);
    if (s == RF_N3DS_AUDIO_STOPPED) return;

    if (s == RF_N3DS_AUDIO_RUNNING || s == RF_N3DS_AUDIO_PAUSED) {
        m_status.store(RF_N3DS_AUDIO_READY, std::memory_order_release);
        if (m_ops.stopWorker) m_ops.stopWorker(m_ops.ctx);
    }

    if (m_acquired.exchange(false, std::memory_order_acq_rel) && m_ops.release) {
        m_ops.release(m_ops.ctx);
    }
    if (m_queue) m_queue->reset();

    m_error.store(RF_N3DS_AUDIO_ERROR_NONE, std::memory_order_relaxed);
    m_status.store(RF_N3DS_AUDIO_STOPPED, std::memory_order_release);
}

}
