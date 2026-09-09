#ifdef __3DS__

#include "rainfall/audio/n3ds/audio_core.h"

#include "rainfall/audio/n3ds_audio.h"
#include "rainfall/platform/ctru_compat.h"

#include <sys/stat.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>

#include "dolphin/types.h"
#include "dolphin/ai.h"

#include "rainfall/audio/audio.h"

using rainfall::n3ds::AiClientState;
using rainfall::n3ds::AudioBlockQueue;
using rainfall::n3ds::AudioDeviceOps;
using rainfall::n3ds::AudioLifecycle;
using rainfall::n3ds::AudioPopResult;
using rainfall::n3ds::kAudioBlockFrames;
using rainfall::n3ds::kAudioBlockSamples;
using rainfall::n3ds::kAudioChannels;
using rainfall::n3ds::kAudioQueueBlocks;
using rainfall::n3ds::PcmVoiceBank;
using rainfall::n3ds::sampleRateHz;

namespace {

constexpr int      kNdspChannel   = 0;
constexpr uint32_t kWaveBufCount  = 4;
constexpr uint32_t kLinearSamples = kWaveBufCount * kAudioBlockSamples;

constexpr size_t kWorkerStackBytes = 16 * 1024;

constexpr s64 kWorkerIdleNs = 3 * 1000 * 1000;

constexpr u64 kWorkerJoinTimeoutNs = 500ull * 1000ull * 1000ull;

ndspWaveBuf g_wave[kWaveBufCount];
s16*        g_linearSamples = nullptr;
Thread      g_worker        = nullptr;

std::atomic<bool> g_workerRunning{false};
std::atomic<bool> g_paused{false};
std::atomic<bool> g_workerAbandoned{false};

LightEvent g_workerWake;
bool       g_workerWakeReady = false;

AudioBlockQueue g_queue;
PcmVoiceBank    g_voices;
AudioLifecycle  g_life;

AiClientState         g_ai;
std::atomic<AIDCallback> g_dmaCallback{nullptr};
std::atomic<uint32_t> g_rateSelector{AI_SAMPLERATE_32KHZ};
std::atomic<bool>     g_muted{false};

s16  g_produceBlock[kAudioBlockSamples];
bool g_inDmaCallback = false;

std::atomic<uint32_t> g_decodeMicrosMax{0};
std::atomic<uint32_t> g_workerMicrosMax{0};
std::atomic<uint32_t> g_lastError{RF_N3DS_AUDIO_ERROR_NONE};

std::atomic<uint32_t> g_ndspDryPasses{0};
std::atomic<uint32_t> g_ndspFreeMax{0};

constexpr uint32_t kPcmSourceCount = 8;

struct PcmSource {
    PCPCMSourceFn fn = nullptr;
    void* user = nullptr;
    float volume = 1.0f;
    uint32_t generation = 0;
};

PcmSource g_sources[kPcmSourceCount];
std::mutex g_audioMixerMutex;
std::mutex g_sourceMutex;
uint32_t g_sourceNextGeneration = 1;

u64 nowMicros() noexcept {
    return (svcGetSystemTick() * 1000000ull) / SYSCLOCK_ARM11;
}

void raiseMax(std::atomic<uint32_t>& slot, u64 value) noexcept {
    const uint32_t v = value > 0xFFFFFFFFull ? 0xFFFFFFFFu
                                             : static_cast<uint32_t>(value);
    uint32_t cur = slot.load(std::memory_order_relaxed);
    while (v > cur && !slot.compare_exchange_weak(cur, v,
                                                  std::memory_order_relaxed,
                                                  std::memory_order_relaxed)) {
    }
}

bool hasDspFirmware() noexcept {
    struct stat st;
    return ::stat("sdmc:/3ds/dspfirm.cdc", &st) == 0;
}

int sourceSlotOf(int handle) noexcept {
    if (handle < 0) return -1;
    const int slot = handle & 0xFF;
    if (slot < 0 || slot >= static_cast<int>(kPcmSourceCount)) return -1;
    const uint32_t generation = static_cast<uint32_t>(handle) >> 8;
    if (generation == 0 || g_sources[slot].generation != generation) return -1;
    return slot;
}

int16_t saturate(int32_t value) noexcept {
    if (value > 32767) return 32767;
    if (value < -32768) return -32768;
    return static_cast<int16_t>(value);
}

void mixSources(int16_t* stereo, uint32_t frames) noexcept {
    if (stereo == nullptr || frames == 0 || frames > kAudioBlockFrames) return;

    int16_t scratch[kAudioBlockSamples];
    std::lock_guard<std::mutex> lock(g_sourceMutex);
    for (PcmSource& source : g_sources) {
        if (source.fn == nullptr) continue;

        std::memset(scratch, 0, sizeof(scratch));
        source.fn(source.user, scratch, static_cast<int>(frames));
        for (uint32_t i = 0; i < frames * kAudioChannels; i++) {
            const int32_t mixed = static_cast<int32_t>(stereo[i]) +
                                  static_cast<int32_t>(scratch[i] * source.volume);
            stereo[i] = saturate(mixed);
        }
    }
}

float channelRateHz() noexcept {
    const uint32_t hz = sampleRateHz(g_rateSelector.load(std::memory_order_relaxed));
    return hz != 0 ? static_cast<float>(hz) : 32000.0f;
}

void configureChannel() noexcept {
    ndspChnReset(kNdspChannel);
    ndspChnSetInterp(kNdspChannel, NDSP_INTERP_LINEAR);
    ndspChnSetRate(kNdspChannel, channelRateHz());
    ndspChnSetFormat(kNdspChannel, NDSP_FORMAT_STEREO_PCM16);

    float mix[12];
    std::memset(mix, 0, sizeof(mix));
    mix[0] = 1.0f;
    mix[1] = 1.0f;
    ndspChnSetMix(kNdspChannel, mix);
}

void ndspFrameCallback(void*) noexcept {
    if (g_workerWakeReady) LightEvent_Signal(&g_workerWake);
}

uint32_t deviceAcquire(void*) noexcept {
    if (g_workerAbandoned.load(std::memory_order_acquire)) {
        return RF_N3DS_AUDIO_ERROR_THREAD;
    }
    if (!hasDspFirmware()) return RF_N3DS_AUDIO_ERROR_DSP_FIRM;

    if (R_FAILED(ndspInit())) return RF_N3DS_AUDIO_ERROR_NDSP_INIT;

    const size_t bytes = static_cast<size_t>(kLinearSamples) * sizeof(s16);
    g_linearSamples = static_cast<s16*>(linearAlloc(bytes));
    if (g_linearSamples == nullptr) {
        ndspExit();
        return RF_N3DS_AUDIO_ERROR_LINEAR_MEMORY;
    }
    std::memset(g_linearSamples, 0, bytes);

    std::memset(g_wave, 0, sizeof(g_wave));
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    configureChannel();

    if (!g_workerWakeReady) {
        LightEvent_Init(&g_workerWake, RESET_ONESHOT);
        g_workerWakeReady = true;
    }
    ndspSetCallback(ndspFrameCallback, nullptr);

    g_paused.store(false, std::memory_order_release);
    g_ndspDryPasses.store(0, std::memory_order_relaxed);
    g_ndspFreeMax.store(0, std::memory_order_relaxed);
    g_decodeMicrosMax.store(0, std::memory_order_relaxed);
    g_workerMicrosMax.store(0, std::memory_order_relaxed);
    return RF_N3DS_AUDIO_ERROR_NONE;
}

void deviceRelease(void*) noexcept {
    if (g_workerAbandoned.load(std::memory_order_acquire)) return;

    ndspSetCallback(nullptr, nullptr);
    ndspChnWaveBufClear(kNdspChannel);
    ndspExit();

    if (g_linearSamples) {
        linearFree(g_linearSamples);
        g_linearSamples = nullptr;
    }
    std::memset(g_wave, 0, sizeof(g_wave));
}

void deviceSetPaused(void*, bool paused) noexcept {
    g_paused.store(paused, std::memory_order_release);
    ndspChnSetPaused(kNdspChannel, paused);
    if (!paused && g_workerWakeReady) LightEvent_Signal(&g_workerWake);
}

void devicePrimeSilence(void*) noexcept {
    ndspChnWaveBufClear(kNdspChannel);
    std::memset(g_wave, 0, sizeof(g_wave));
    if (g_linearSamples == nullptr) return;

    std::memset(g_linearSamples, 0, kAudioBlockSamples * sizeof(s16));
    DSP_FlushDataCache(g_linearSamples, kAudioBlockSamples * sizeof(s16));
    g_wave[0].data_vaddr = g_linearSamples;
    g_wave[0].nsamples   = kAudioBlockFrames;
    g_wave[0].looping    = false;
    ndspChnWaveBufAdd(kNdspChannel, &g_wave[0]);
}

void invokeProducer() noexcept {
    const u64 start = nowMicros();

    g_inDmaCallback = true;
    {
        std::lock_guard<std::mutex> mixerLock(g_audioMixerMutex);
        const AIDCallback callback = g_dmaCallback.load(std::memory_order_acquire);
        if (callback != nullptr) callback();
    }
    g_inDmaCallback = false;

    raiseMax(g_decodeMicrosMax, nowMicros() - start);
}

void produceVoicesOnly() noexcept {
    std::memset(g_produceBlock, 0, sizeof(g_produceBlock));
    g_voices.mix(g_produceBlock, kAudioBlockFrames);
    mixSources(g_produceBlock, kAudioBlockFrames);
    if (g_muted.load(std::memory_order_relaxed)) {
        std::memset(g_produceBlock, 0, sizeof(g_produceBlock));
    }
    g_queue.push(g_produceBlock, kAudioBlockFrames);
}

void workerProc(void*) noexcept {
    while (g_workerRunning.load(std::memory_order_acquire)) {
        const u64 passStart = nowMicros();

        if (!g_paused.load(std::memory_order_acquire) &&
            g_life.acceptsProduction()) {
            for (uint32_t i = 0; i < kAudioQueueBlocks; i++) {
                if (g_queue.depth() >= kAudioQueueBlocks) break;
                if (!g_workerRunning.load(std::memory_order_acquire)) break;

                if (g_ai.dmaEnabled() &&
                    g_dmaCallback.load(std::memory_order_acquire) != nullptr) {
                    invokeProducer();
                } else {
                    produceVoicesOnly();
                }
            }

            uint32_t freeAtPassStart = 0;
            for (uint32_t i = 0; i < kWaveBufCount; i++) {
                const u8 st = g_wave[i].status;
                if (st == NDSP_WBUF_FREE || st == NDSP_WBUF_DONE) freeAtPassStart++;
            }
            raiseMax(g_ndspFreeMax, freeAtPassStart);
            if (freeAtPassStart == kWaveBufCount) {
                g_ndspDryPasses.fetch_add(1, std::memory_order_relaxed);
            }

            for (uint32_t i = 0; i < kWaveBufCount; i++) {
                if (!g_workerRunning.load(std::memory_order_acquire)) break;
                ndspWaveBuf* wb = &g_wave[i];
                if (wb->status != NDSP_WBUF_FREE && wb->status != NDSP_WBUF_DONE) {
                    continue;
                }

                s16* dst = g_linearSamples + static_cast<size_t>(i) * kAudioBlockSamples;
                g_queue.pop(dst, kAudioBlockFrames);
                if (g_muted.load(std::memory_order_relaxed)) {
                    std::memset(dst, 0, kAudioBlockSamples * sizeof(s16));
                }

                const u32 bytes = kAudioBlockSamples * sizeof(s16);
                DSP_FlushDataCache(dst, bytes);

                std::memset(wb, 0, sizeof(*wb));
                wb->data_vaddr = dst;
                wb->nsamples   = kAudioBlockFrames;
                wb->looping    = false;
                ndspChnWaveBufAdd(kNdspChannel, wb);
            }
        }

        raiseMax(g_workerMicrosMax, nowMicros() - passStart);

        LightEvent_WaitTimeout(&g_workerWake, kWorkerIdleNs);
    }
}

bool deviceStartWorker(void*) noexcept {
    if (g_worker != nullptr) return true;

    __ctru_s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    prio -= 1;
    if (prio < 0x18) prio = 0x18;

    g_workerRunning.store(true, std::memory_order_release);
    g_worker = threadCreate(workerProc, nullptr, kWorkerStackBytes, prio, -2, false);
    if (g_worker == nullptr) {
        g_worker = threadCreate(workerProc, nullptr, kWorkerStackBytes, prio, 0, false);
    }
    if (g_worker == nullptr) {
        g_workerRunning.store(false, std::memory_order_release);
        g_lastError.store(RF_N3DS_AUDIO_ERROR_THREAD, std::memory_order_relaxed);
        return false;
    }
    return true;
}

void deviceStopWorker(void*) noexcept {
    if (g_worker == nullptr) return;

    g_workerRunning.store(false, std::memory_order_release);
    if (g_workerWakeReady) LightEvent_Signal(&g_workerWake);

    if (R_FAILED(threadJoin(g_worker, kWorkerJoinTimeoutNs))) {
        g_lastError.store(RF_N3DS_AUDIO_ERROR_THREAD, std::memory_order_relaxed);
        g_workerAbandoned.store(true, std::memory_order_release);
        threadDetach(g_worker);
        g_worker = nullptr;
        return;
    }

    threadFree(g_worker);
    g_worker = nullptr;

    g_voices.reap();
}

AudioDeviceOps makeOps() noexcept {
    AudioDeviceOps ops;
    ops.acquire         = deviceAcquire;
    ops.startWorker     = deviceStartWorker;
    ops.stopWorker      = deviceStopWorker;
    ops.setDevicePaused = deviceSetPaused;
    ops.primeSilence    = devicePrimeSilence;
    ops.release         = deviceRelease;
    ops.ctx             = nullptr;
    return ops;
}

bool g_bound = false;

void ensureBound() noexcept {
    if (g_bound) return;
    g_life.bind(makeOps(), &g_queue);
    g_bound = true;
}

}

extern "C" bool rfN3dsAudioInit(void) {
    ensureBound();
    g_lastError.store(RF_N3DS_AUDIO_ERROR_NONE, std::memory_order_relaxed);
    if (!g_life.init()) {
        g_lastError.store(g_life.lastError(), std::memory_order_relaxed);
        return false;
    }
    g_ai.init();
    return true;
}

extern "C" bool rfN3dsAudioStart(void) {
    ensureBound();
    if (!g_life.start()) {
        g_lastError.store(g_life.lastError(), std::memory_order_relaxed);
        return false;
    }
    return true;
}

extern "C" void rfN3dsAudioSetPaused(bool paused) {
    ensureBound();
    g_life.setPaused(paused);
}

extern "C" void rfN3dsAudioStop(void) {
    ensureBound();
    g_ai.setDmaEnabled(false);
    g_life.stop();
}

extern "C" void rfN3dsAudioShutdown(void) {
    ensureBound();
    g_life.shutdown();
    g_ai.reset();
    g_dmaCallback.store(nullptr, std::memory_order_release);
    if (!g_workerAbandoned.load(std::memory_order_acquire)) {
        g_voices.reset();
    }
}

extern "C" RFN3DSAudioStats rfN3dsAudioGetStats(void) {
    uint32_t err = g_life.lastError();
    if (err == RF_N3DS_AUDIO_ERROR_NONE) {
        err = g_lastError.load(std::memory_order_relaxed);
    }
    return g_queue.stats(g_life.status(), err, g_voices.activeVoices(),
                         g_decodeMicrosMax.load(std::memory_order_relaxed),
                         g_workerMicrosMax.load(std::memory_order_relaxed),
                         g_ndspDryPasses.load(std::memory_order_relaxed),
                         g_ndspFreeMax.load(std::memory_order_relaxed));
}

extern "C" {

void AIInit(u8* stack) {
    (void)stack;
    ensureBound();
    if (g_life.status() == RF_N3DS_AUDIO_STOPPED && !g_life.init()) {
        g_lastError.store(g_life.lastError(), std::memory_order_relaxed);
        return;
    }
    g_ai.init();
}

void AIReset(void) {
    ensureBound();
    g_life.stop();
    g_ai.aiReset();
    g_dmaCallback.store(nullptr, std::memory_order_release);
    g_voices.stopAll();
    g_queue.discard();
}

AIDCallback AIRegisterDMACallback(AIDCallback callback) {
    return g_dmaCallback.exchange(callback, std::memory_order_acq_rel);
}

void AIInitDMA(uintptr_t start_addr, u32 length) {
    g_ai.setDmaRegisters(start_addr, length);

    if (!g_inDmaCallback || start_addr == 0) {
        g_lastError.store(RF_N3DS_AUDIO_ERROR_UNSUPPORTED, std::memory_order_relaxed);
        return;
    }

    if ((start_addr % (sizeof(s16) * kAudioChannels)) != 0 ||
        length == 0 || (length % (sizeof(s16) * kAudioChannels)) != 0) {
        g_lastError.store(RF_N3DS_AUDIO_ERROR_BUFFER, std::memory_order_relaxed);
        return;
    }

    const u32 frames = length / (sizeof(s16) * kAudioChannels);
    if (frames > kAudioBlockFrames) {
        g_lastError.store(RF_N3DS_AUDIO_ERROR_UNSUPPORTED, std::memory_order_relaxed);
        return;
    }

    const s16* src = reinterpret_cast<const s16*>(start_addr);
    const u32 samples = frames * kAudioChannels;
    std::memcpy(g_produceBlock, src, samples * sizeof(s16));
    if (samples < kAudioBlockSamples) {
        std::memset(g_produceBlock + samples, 0,
                    (kAudioBlockSamples - samples) * sizeof(s16));
    }

    g_voices.mix(g_produceBlock, frames);
    mixSources(g_produceBlock, frames);
    if (g_muted.load(std::memory_order_relaxed)) {
        std::memset(g_produceBlock, 0, sizeof(g_produceBlock));
    }

    g_queue.push(g_produceBlock, frames);
}

BOOL AIGetDMAEnableFlag(void) {
    return g_ai.dmaEnabled() ? TRUE : FALSE;
}

void AIStartDMA(void) {
    ensureBound();
    if (!g_ai.initialized()) {
        g_lastError.store(RF_N3DS_AUDIO_ERROR_NDSP_INIT, std::memory_order_relaxed);
        return;
    }
    if (g_life.status() == RF_N3DS_AUDIO_STOPPED && !g_life.init()) {
        g_lastError.store(g_life.lastError(), std::memory_order_relaxed);
        return;
    }
    if (g_life.status() == RF_N3DS_AUDIO_READY && !g_life.start()) {
        g_lastError.store(g_life.lastError(), std::memory_order_relaxed);
        return;
    }
    g_ai.setDmaEnabled(true);
    if (g_workerWakeReady) LightEvent_Signal(&g_workerWake);
}

void AIStopDMA(void) {
    g_ai.setDmaEnabled(false);
    g_life.stop();
}

u32 AIGetDMABytesLeft(void) {
    g_lastError.store(RF_N3DS_AUDIO_ERROR_UNSUPPORTED, std::memory_order_relaxed);
    return 0;
}

uintptr_t AIGetDMAStartAddr(void) { return g_ai.dmaStartAddr(); }

u32 AIGetDMALength(void) { return g_ai.dmaLength(); }

BOOL AICheckInit(void) {
    return g_ai.initialized() ? TRUE : FALSE;
}

void AISetDSPSampleRate(u32 rate) {
    if (sampleRateHz(rate) == 0) {
        g_lastError.store(RF_N3DS_AUDIO_ERROR_RATE, std::memory_order_relaxed);
        return;
    }
    if (g_rateSelector.exchange(rate, std::memory_order_acq_rel) == rate) return;
    if (g_life.status() != RF_N3DS_AUDIO_STOPPED &&
        g_life.status() != RF_N3DS_AUDIO_FAILED) {
        ndspChnSetRate(kNdspChannel, channelRateHz());
    }
}

u32 AIGetDSPSampleRate(void) {
    return g_rateSelector.load(std::memory_order_relaxed);
}

AISCallback AIRegisterStreamCallback(AISCallback callback) {
    if (callback != nullptr) {
        g_lastError.store(RF_N3DS_AUDIO_ERROR_UNSUPPORTED, std::memory_order_relaxed);
    }
    return nullptr;
}

u32 AIGetStreamSampleCount(void) {
    g_lastError.store(RF_N3DS_AUDIO_ERROR_UNSUPPORTED, std::memory_order_relaxed);
    return 0;
}

void AIResetStreamSampleCount(void) {
    g_lastError.store(RF_N3DS_AUDIO_ERROR_UNSUPPORTED, std::memory_order_relaxed);
}

void AISetStreamTrigger(u32) {
    g_lastError.store(RF_N3DS_AUDIO_ERROR_UNSUPPORTED, std::memory_order_relaxed);
}

u32 AIGetStreamTrigger(void) {
    g_lastError.store(RF_N3DS_AUDIO_ERROR_UNSUPPORTED, std::memory_order_relaxed);
    return 0;
}

void AISetStreamPlayState(u32) {
    g_lastError.store(RF_N3DS_AUDIO_ERROR_UNSUPPORTED, std::memory_order_relaxed);
}

u32 AIGetStreamPlayState(void) {
    g_lastError.store(RF_N3DS_AUDIO_ERROR_UNSUPPORTED, std::memory_order_relaxed);
    return 0;
}

void AISetStreamSampleRate(u32) {
    g_lastError.store(RF_N3DS_AUDIO_ERROR_UNSUPPORTED, std::memory_order_relaxed);
}

u32 AIGetStreamSampleRate(void) {
    g_lastError.store(RF_N3DS_AUDIO_ERROR_UNSUPPORTED, std::memory_order_relaxed);
    return 0;
}

void AISetStreamVolLeft(u8) {
    g_lastError.store(RF_N3DS_AUDIO_ERROR_UNSUPPORTED, std::memory_order_relaxed);
}

u8 AIGetStreamVolLeft(void) {
    g_lastError.store(RF_N3DS_AUDIO_ERROR_UNSUPPORTED, std::memory_order_relaxed);
    return 0;
}

void AISetStreamVolRight(u8) {
    g_lastError.store(RF_N3DS_AUDIO_ERROR_UNSUPPORTED, std::memory_order_relaxed);
}

u8 AIGetStreamVolRight(void) {
    g_lastError.store(RF_N3DS_AUDIO_ERROR_UNSUPPORTED, std::memory_order_relaxed);
    return 0;
}

static u32 g_dspMailbox = 0xDCD10001;

void DSPInit(void) {}
u32 DSPCheckMailToDSP(void) { return 0; }
u32 DSPCheckMailFromDSP(void) { return 1; }
u32 DSPReadMailFromDSP(void) { return g_dspMailbox; }
void DSPSendMailToDSP(u32 mail) {
    if (mail == 0xCDD10001) g_dspMailbox = 0xDCD10001;
    else if (mail == 0xCDD10003) g_dspMailbox = 0xDCD10003;
}
void DSPAssertInt(void) {}

}

int submitPcmInternal(const s16* samples, int numFrames, int channels,
                      float volume, float pan, bool loop) {
    if (samples == nullptr || numFrames <= 0 ||
        (channels != 1 && channels != 2) || !std::isfinite(volume) ||
        !std::isfinite(pan)) {
        g_lastError.store(RF_N3DS_AUDIO_ERROR_BUFFER, std::memory_order_relaxed);
        return -1;
    }
    const int handle = g_voices.submit(samples, static_cast<uint32_t>(numFrames),
                                       static_cast<uint32_t>(channels), volume,
                                       loop);
    if (handle < 0) {
        g_lastError.store(RF_N3DS_AUDIO_ERROR_BUFFER, std::memory_order_relaxed);
        return -1;
    }
    if (!g_voices.setPan(handle, pan)) {
        g_voices.stop(handle);
        g_lastError.store(RF_N3DS_AUDIO_ERROR_BUFFER, std::memory_order_relaxed);
        return -1;
    }
    return handle;
}

int PC_SubmitPCM(const s16* samples, int numFrames, int channels, float volume,
                 bool loop) {
    return submitPcmInternal(samples, numFrames, channels, volume, 0.5f, loop);
}

int PC_SubmitPCMPanned(const s16* samples, int numFrames, int channels,
                       float volume, float pan, bool loop) {
    return submitPcmInternal(samples, numFrames, channels, volume, pan, loop);
}

void PC_StopPCM(int handle) {
    g_voices.stop(handle);
}

void PC_SetPCMVolume(int handle, float volume) { g_voices.setVolume(handle, volume); }

void PC_SetPCMPan(int handle, float pan) {
    if (!g_voices.setPan(handle, pan)) {
        g_lastError.store(RF_N3DS_AUDIO_ERROR_BUFFER, std::memory_order_relaxed);
    }
}

int PC_GetFreePCMStreams(void) {
    const uint32_t active = g_voices.activeVoices();
    return active >= rainfall::n3ds::kPcmVoiceCount
               ? 0
               : static_cast<int>(rainfall::n3ds::kPcmVoiceCount - active);
}

bool PC_IsPCMPlaying(int handle) { return g_voices.isPlaying(handle); }

void PC_StopAllPCM(void) { g_voices.stopAll(); }

void PC_DspPanic(void) {
    const auto status = g_life.status();
    g_life.stop();
    g_ai.setDmaEnabled(false);
    g_dmaCallback.store(nullptr, std::memory_order_release);
    g_voices.stopAll();
    g_queue.discard();
    if (status == RF_N3DS_AUDIO_RUNNING || status == RF_N3DS_AUDIO_PAUSED) {
        ndspChnWaveBufClear(kNdspChannel);
        configureChannel();
    }
    g_lastError.store(RF_N3DS_AUDIO_ERROR_NDSP_INIT, std::memory_order_relaxed);
}

void rfAudioMixerLock(void) {
    g_audioMixerMutex.lock();
}

void rfAudioMixerUnlock(void) {
    g_audioMixerMutex.unlock();
}

int PC_AddPCMSource(PCPCMSourceFn callback, void* user) {
    if (callback == nullptr) return -1;

    std::lock_guard<std::mutex> lock(g_sourceMutex);
    for (uint32_t i = 0; i < kPcmSourceCount; i++) {
        PcmSource& source = g_sources[i];
        if (source.fn != nullptr) continue;
        uint32_t generation = g_sourceNextGeneration++;
        if (g_sourceNextGeneration > 0x7FFFFFu) g_sourceNextGeneration = 1;
        if (generation == 0) generation = g_sourceNextGeneration++;
        source.fn = callback;
        source.user = user;
        source.volume = 1.0f;
        source.generation = generation;
        return static_cast<int>((generation << 8) | i);
    }
    return -1;
}

void PC_RemovePCMSource(int handle) {
    std::lock_guard<std::mutex> lock(g_sourceMutex);
    const int slot = sourceSlotOf(handle);
    if (slot < 0) return;
    g_sources[slot].fn = nullptr;
    g_sources[slot].user = nullptr;
    g_sources[slot].volume = 1.0f;
}

void PC_SetPCMSourceVolume(int handle, float volume) {
    if (!std::isfinite(volume)) {
        g_lastError.store(RF_N3DS_AUDIO_ERROR_BUFFER, std::memory_order_relaxed);
        return;
    }
    volume = std::clamp(volume, 0.0f, 1.0f);
    std::lock_guard<std::mutex> lock(g_sourceMutex);
    const int slot = sourceSlotOf(handle);
    if (slot >= 0) g_sources[slot].volume = volume;
}

int PC_GetQueuedAudioFrames(void) {
    return static_cast<int>(g_queue.depth() * kAudioBlockFrames);
}

void PC_GetAudioStatus(bool* initialized, bool* running, int* activeVoices) {
    const uint32_t status = g_life.status();
    if (initialized) {
        *initialized = status == RF_N3DS_AUDIO_READY ||
                       status == RF_N3DS_AUDIO_RUNNING ||
                       status == RF_N3DS_AUDIO_PAUSED;
    }
    if (running) *running = status == RF_N3DS_AUDIO_RUNNING;
    if (activeVoices) *activeVoices = static_cast<int>(g_voices.activeVoices());
}

extern "C" int pcAudioGetMuted(void) {
    return g_muted.load(std::memory_order_relaxed) ? 1 : 0;
}

extern "C" void pcAudioSetMuted(int muted) {
    g_muted.store(muted != 0, std::memory_order_relaxed);
}

class RFAudioBackendN3DS final : public IRFAudioBackend {
public:
    int submitPCM(const s16* samples, int numFrames, int channels, float volume,
                  bool loop) override {
        return PC_SubmitPCM(samples, numFrames, channels, volume, loop);
    }

    int submitPCMPanned(const s16* samples, int numFrames, int channels,
                        float volume, float pan, bool loop) override {
        return PC_SubmitPCMPanned(samples, numFrames, channels, volume, pan, loop);
    }

    void setPCMPan(int handle, float pan) override { PC_SetPCMPan(handle, pan); }

    int getFreePCMStreams() override { return PC_GetFreePCMStreams(); }

    void stopPCM(int handle) override { PC_StopPCM(handle); }

    void setPCMVolume(int handle, float volume) override {
        PC_SetPCMVolume(handle, volume);
    }

    bool isPCMPlaying(int handle) override { return PC_IsPCMPlaying(handle); }

    void stopAllPCM() override { PC_StopAllPCM(); }

    int addPCMSource(PCPCMSourceFn callback, void* user) override {
        return PC_AddPCMSource(callback, user);
    }

    void removePCMSource(int handle) override { PC_RemovePCMSource(handle); }

    void setPCMSourceVolume(int handle, float volume) override {
        PC_SetPCMSourceVolume(handle, volume);
    }

    int getQueuedAudioFrames() override { return PC_GetQueuedAudioFrames(); }
};

static RFAudioBackendN3DS s_audioBackend;

IRFAudioBackend& rfAudioBackend() {
    return s_audioBackend;
}

#endif
