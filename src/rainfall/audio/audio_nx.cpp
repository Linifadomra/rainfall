#include "rainfall/log.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <atomic>

#include <switch.h>

#include "dolphin/types.h"
#include "dolphin/ai.h"
#include "dolphin/dsp.h"
#include "dolphin/ar.h"

#include "rainfall/platform/pc.h"
#include "rainfall/audio/audio.h"
#include "audio_engine_pc.h"

namespace rainfall::audio {
static const s16 ADPCM_COEF[16][2] = {
    {0x0000, 0x0000},
    {0x0800, 0x0000},
    {0x0000, 0x0800},
    {0x0400, 0x0400},
    {0x1000, (s16)0xF800},
    {0x0E00, (s16)0xFA00},
    {0x0C00, (s16)0xFC00},
    {0x1200, (s16)0xF600},
    {0x1068, (s16)0xF738},
    {0x12C0, (s16)0xF704},
    {0x1400, (s16)0xF400},
    {0x0800, (s16)0xF800},
    {0x0400, (s16)0xFC00},
    {(s16)0xFC00, 0x0400},
    {(s16)0xFC00, 0x0000},
    {(s16)0xF800, 0x0000}
};

struct ADPCMState {
    s16 yn1;
    s16 yn2;
    u8 pred_scale;
};

#define NX_AUDIO_MIX_SAMPLE_RATE     32000
#define NX_AUDIO_DEVICE_SAMPLE_RATE  48000
#define NX_AUDIO_CHANNELS            2
#define NX_DMA_FRAME_SAMPLES         560
#define NX_AUDIO_BUFFER_COUNT        4
#define NX_AUDIO_DMA_QUEUE_CAPACITY  8
#define NX_AUDIO_DMA_ALIGNMENT       32
#define NX_AUDIO_THREAD_STACK_SIZE   (64 * 1024)
#define NX_AUDIO_THREAD_PRIO         0x2C
#define NX_AUDIO_THREAD_CORE         2
#define NX_AUDIO_WAIT_TIMEOUT_NS     25000000ULL
} // namespace rainfall::audio


extern "C" u32 pcGetCurrentFrame();
extern "C" void NXAuxAudio_Mix(s16* stereoInterleaved, int frameCount) __attribute__((weak));

namespace rainfall::audio {
static bool g_audioInitialized = false;
static bool g_audioRunning = false;
static bool g_audoutStarted = false;
static AIDCallback g_dmaCallback = nullptr;
static u32 g_dspSampleRate = AI_SAMPLERATE_48KHZ;
static uintptr_t g_dmaStartAddr = 0;
static u32 g_dmaLength = 0;
static bool g_dmaEnabled = false;
static std::atomic<bool> g_inDMACallback{false};
static std::atomic<bool> g_nxAudioMuted{false};

struct NXDMAFrameQueue {
    s16 samples[NX_AUDIO_DMA_QUEUE_CAPACITY][NX_DMA_FRAME_SAMPLES * NX_AUDIO_CHANNELS];
    u16 frames[NX_AUDIO_DMA_QUEUE_CAPACITY];
    u32 readIndex;
    u32 writeIndex;
    u32 count;
};

static NXDMAFrameQueue g_dmaQueue = {};

static Thread g_audioThread;
static bool g_audioThreadCreated = false;
static std::atomic<bool> g_audioThreadRunning{false};
static Mutex g_audioStateLock = 0;
static RMutex g_audioMixerLock = {};
static float g_resamplePos = 0.0f;
} // namespace rainfall::audio


void rainfall::audio::mixerLock() {
    rmutexLock(&g_audioMixerLock);
}

void rainfall::audio::mixerUnlock() {
    rmutexUnlock(&g_audioMixerLock);
}

namespace rainfall::audio {
static size_t alignBufferSize(size_t n) {
    return (n + 0xFFFu) & ~0xFFFu;
}

static void* allocAudioAligned(size_t alignment, size_t size) {
    return memalign(alignment, size);
}

struct NXAudoBufferState {
    AudioOutBuffer out;
    s16* samples;
    size_t sampleCapacityBytes;
    std::atomic<u32> queueState;
};

static NXAudoBufferState g_buffers[NX_AUDIO_BUFFER_COUNT];

enum NXAudioBufferQueueState : u32 {
    NX_AUDIO_BUFFER_FREE = 0,
    NX_AUDIO_BUFFER_FILLING,
    NX_AUDIO_BUFFER_QUEUED,
};

static Result nxThreadSetCoreMask(Handle threadHandle, s32 core) {
    return svcSetThreadCoreMask(threadHandle, core, BIT(core));
}

static void resetQueuedBufferStates() {
    for (u32 i = 0; i < NX_AUDIO_BUFFER_COUNT; i++) {
        g_buffers[i].queueState.store(NX_AUDIO_BUFFER_FREE, std::memory_order_release);
        g_buffers[i].out.next = nullptr;
    }
}

static void resetMixerStateLocked() {
    g_dmaStartAddr = 0;
    g_dmaLength = 0;
    g_dmaEnabled = false;
    g_dmaCallback = nullptr;
    g_resamplePos = 0.0f;
    g_dmaQueue.readIndex = 0;
    g_dmaQueue.writeIndex = 0;
    g_dmaQueue.count = 0;
}

static void clearDMAQueueLocked() {
    g_dmaQueue.readIndex = 0;
    g_dmaQueue.writeIndex = 0;
    g_dmaQueue.count = 0;
}

static void pushDMAFrameLocked(const s16* samples, u32 frames) {
    if (!samples || frames == 0) {
        return;
    }

    if (frames > NX_DMA_FRAME_SAMPLES) {
        frames = NX_DMA_FRAME_SAMPLES;
    }

    if (g_dmaQueue.count >= NX_AUDIO_DMA_QUEUE_CAPACITY) {
        g_dmaQueue.readIndex = (g_dmaQueue.readIndex + 1) % NX_AUDIO_DMA_QUEUE_CAPACITY;
        g_dmaQueue.count--;
    }

    const u32 slot = g_dmaQueue.writeIndex;
    memcpy(g_dmaQueue.samples[slot], samples, frames * NX_AUDIO_CHANNELS * sizeof(s16));
    g_dmaQueue.frames[slot] = (u16)frames;
    g_dmaQueue.writeIndex = (g_dmaQueue.writeIndex + 1) % NX_AUDIO_DMA_QUEUE_CAPACITY;
    g_dmaQueue.count++;
}

static bool popDMAFrameLocked(s16* dst, u32* outFrames) {
    if (!dst || !outFrames || g_dmaQueue.count == 0) {
        if (outFrames) {
            *outFrames = 0;
        }
        return false;
    }

    const u32 slot = g_dmaQueue.readIndex;
    const u32 frames = g_dmaQueue.frames[slot];
    memcpy(dst, g_dmaQueue.samples[slot], frames * NX_AUDIO_CHANNELS * sizeof(s16));
    g_dmaQueue.readIndex = (g_dmaQueue.readIndex + 1) % NX_AUDIO_DMA_QUEUE_CAPACITY;
    g_dmaQueue.count--;
    *outFrames = frames;
    return true;
}

static bool runDMACallbackIfNeeded(bool dmaEnabled, AIDCallback callback) {
    if (!dmaEnabled || !callback) {
        return false;
    }

    const bool gated = PC_BeginInterruptCallback() != FALSE;
    g_inDMACallback.store(true, std::memory_order_release);
    rmutexLock(&g_audioMixerLock);
    callback();
    rmutexUnlock(&g_audioMixerLock);
    g_inDMACallback.store(false, std::memory_order_release);
    if (gated) {
        PC_EndInterruptCallback();
    }
    return true;
}

static bool isValidDMALength(u32 length) {
    return length != 0 && (length % NX_AUDIO_DMA_ALIGNMENT) == 0;
}

static void stopAudioThreadIfRunning() {
    if (!g_audioThreadCreated) {
        return;
    }

    g_audioThreadRunning.store(false, std::memory_order_release);
    threadWaitForExit(&g_audioThread);
    threadClose(&g_audioThread);
    g_audioThreadCreated = false;
}

struct ASTHeader {
    u32 magic;
    u32 fileSize;
    u16 format;
    u16 channels;
    u32 sampleRate;
    u32 totalSamples;
    u32 loopStart;
    u32 loopEnd;
    u32 blockSize;
    u32 padding[4];
};

static FILE* g_astFile = nullptr;
static ASTHeader g_astHeader;
static bool g_astPlaying = false;
static volatile float g_astStreamVolume = 1.0f;
static u32 g_astTokenCounter = 0;
static u32 g_astOwner = 0;
static bool g_astLooping = true;
static u32 g_astCurrentBlock = 0;
static s16 g_astDecodeBuffer[65536];
static u32 g_astDecodePos = 0;
static u32 g_astDecodeLen = 0;
static ADPCMState g_astAdpcmL;
static ADPCMState g_astAdpcmR;
static Mutex g_astDecodeLock = 0;
static char g_astPath[512] = {};
static double g_astPlayedSamples = 0.0;
} // namespace rainfall::audio


void PC_StopAST(u32 token);

namespace rainfall::audio {
static void decodeAFCADPCM(const u8* src, s16* dst, int numSamples, ADPCMState* state, int stride) {
    int srcIdx = 0;
    int dstIdx = 0;

    s32 hist1 = state->yn1;
    s32 hist2 = state->yn2;

    for (int s = 0; s < numSamples; ) {
        u8 header = src[srcIdx++];
        int scale = 1 << ((header >> 4) & 0xF);
        int coefIdx = header & 0xF;
        s32 coef1 = ADPCM_COEF[coefIdx][0];
        s32 coef2 = ADPCM_COEF[coefIdx][1];

        for (int i = 0; i < 8 && s < numSamples; i++) {
            u8 byte = src[srcIdx++];

            s32 nibble = (byte >> 4) & 0xF;
            if (nibble >= 8) nibble -= 16;

            s32 prediction = (coef1 * hist1 + coef2 * hist2) >> 11;
            s32 sample = prediction + nibble * scale;
            if (sample > 32767) sample = 32767;
            if (sample < -32768) sample = -32768;

            hist2 = hist1;
            hist1 = sample;
            dst[dstIdx] = (s16)sample;
            dstIdx += stride;
            s++;

            if (s >= numSamples) break;

            nibble = byte & 0xF;
            if (nibble >= 8) nibble -= 16;

            prediction = (coef1 * hist1 + coef2 * hist2) >> 11;
            sample = prediction + nibble * scale;
            if (sample > 32767) sample = 32767;
            if (sample < -32768) sample = -32768;

            hist2 = hist1;
            hist1 = sample;
            dst[dstIdx] = (s16)sample;
            dstIdx += stride;
            s++;
        }
    }

    state->yn1 = (s16)hist1;
    state->yn2 = (s16)hist2;
}

static bool decodeNextASTBlock() {
    if (!g_astFile || !g_astPlaying) return false;

    u8 blockHeader[32];
    if (fread(blockHeader, 1, 32, g_astFile) != 32) {
        if (g_astLooping) {
            fseek(g_astFile, 0x40, SEEK_SET);
            g_astCurrentBlock = 0;
            g_astAdpcmL = {0, 0, 0};
            g_astAdpcmR = {0, 0, 0};
            if (fread(blockHeader, 1, 32, g_astFile) != 32) {
                return false;
            }
        } else {
            g_astPlaying = false;
            return false;
        }
    }

    if (blockHeader[0] != 'B' || blockHeader[1] != 'L' || blockHeader[2] != 'C' || blockHeader[3] != 'K') {
        g_astPlaying = false;
        return false;
    }

    u32 perChannelBytes = ((u32)blockHeader[4] << 24) | ((u32)blockHeader[5] << 16) |
                          ((u32)blockHeader[6] << 8) | blockHeader[7];
    u32 totalAudioBytes = perChannelBytes * g_astHeader.channels;

    if (totalAudioBytes > 65536) {
        g_astPlaying = false;
        return false;
    }

    static u8 blockData[65536];
    if (fread(blockData, 1, totalAudioBytes, g_astFile) != totalAudioBytes) {
        g_astPlaying = false;
        return false;
    }

    u32 samplesPerChannel = 0;
    if (g_astHeader.format == 0) {
        samplesPerChannel = (perChannelBytes * 16) / 9;
        if (samplesPerChannel > 32768) samplesPerChannel = 32768;

        decodeAFCADPCM(blockData, g_astDecodeBuffer, (int)samplesPerChannel, &g_astAdpcmL, g_astHeader.channels);
        if (g_astHeader.channels == 2) {
            decodeAFCADPCM(blockData + perChannelBytes, g_astDecodeBuffer + 1, (int)samplesPerChannel, &g_astAdpcmR, 2);
        }
    } else {
        samplesPerChannel = perChannelBytes / 2;
        if (samplesPerChannel > 16384) samplesPerChannel = 16384;

        for (u32 i = 0; i < samplesPerChannel; i++) {
            s16 sampleL = (s16)((blockData[i * 2] << 8) | blockData[i * 2 + 1]);
            g_astDecodeBuffer[i * g_astHeader.channels] = sampleL;

            if (g_astHeader.channels == 2) {
                u32 rOffset = perChannelBytes + i * 2;
                s16 sampleR = (s16)((blockData[rOffset] << 8) | blockData[rOffset + 1]);
                g_astDecodeBuffer[i * 2 + 1] = sampleR;
            }
        }
    }

    g_astDecodePos = 0;
    g_astDecodeLen = samplesPerChannel * g_astHeader.channels;
    g_astCurrentBlock++;
    return true;
}

static float g_astResamplePos = 0.0f;

static bool astSeekToSample(u64 sample) {
    if (!g_astFile || !g_astPlaying || g_astHeader.channels == 0) return false;
    if (sample >= g_astHeader.totalSamples) return false;

    const u32 blockSamples = (g_astHeader.format == 0) ? (g_astHeader.blockSize * 16) / 9 : g_astHeader.blockSize / 2;
    if (blockSamples == 0) return false;

    const u32 block = (u32)(sample / blockSamples);
    const long offset = (long)(0x40 + (long)block * (long)(g_astHeader.blockSize * g_astHeader.channels + 32));
    if (fseek(g_astFile, offset, SEEK_SET) != 0) {
        g_astPlaying = false;
        return false;
    }

    g_astCurrentBlock = block;
    g_astAdpcmL = {0, 0, 0};
    g_astAdpcmR = {0, 0, 0};
    g_astDecodePos = 0;
    g_astDecodeLen = 0;
    if (!decodeNextASTBlock()) return false;

    const u32 channels = (g_astHeader.channels == 2) ? 2 : 1;
    const u32 totalFrames = g_astDecodeLen / channels;
    const u32 skipFrames = (u32)(sample - (u64)block * blockSamples);
    g_astResamplePos = (float)(skipFrames < totalFrames ? skipFrames : 0);
    g_astPlayedSamples = (double)sample;
    return true;
}

void PC_MixAST(s16* output, int numSamples) {
    mutexLock(&g_astDecodeLock);

    if (!g_astPlaying || !g_astFile) {
        mutexUnlock(&g_astDecodeLock);
        return;
    }

    const int channels = (g_astHeader.channels == 2) ? 2 : 1;
    if (channels <= 0) {
        mutexUnlock(&g_astDecodeLock);
        return;
    }
    const float astStep   = (float)g_astHeader.sampleRate / (float)NX_AUDIO_MIX_SAMPLE_RATE;
    if (astStep <= 0.0f) {
        mutexUnlock(&g_astDecodeLock);
        return;
    }

    for (int i = 0; i < numSamples; i++) {
        int totalFrames = (int)(g_astDecodeLen / channels);
        if (totalFrames <= 0) {
            if (!decodeNextASTBlock()) {
                mutexUnlock(&g_astDecodeLock);
                return;
            }
            totalFrames = (int)(g_astDecodeLen / channels);
            if (totalFrames <= 0) {
                mutexUnlock(&g_astDecodeLock);
                return;
            }
        }

        while ((int)g_astResamplePos >= totalFrames) {
            g_astResamplePos -= (float)totalFrames;
            if (!decodeNextASTBlock()) {
                mutexUnlock(&g_astDecodeLock);
                return;
            }
            totalFrames = (int)(g_astDecodeLen / channels);
        }

        int   idx0 = (int)g_astResamplePos;
        float frac = g_astResamplePos - (float)idx0;
        int   idx1 = idx0 + 1;

        s16 s0L = g_astDecodeBuffer[idx0 * channels];
        s16 s0R = (channels == 2) ? g_astDecodeBuffer[idx0 * channels + 1] : s0L;
        s16 s1L, s1R;

        if (idx1 < totalFrames) {
            s1L = g_astDecodeBuffer[idx1 * channels];
            s1R = (channels == 2) ? g_astDecodeBuffer[idx1 * channels + 1] : s1L;
        } else {
            s1L = s0L;
            s1R = s0R;
        }

        const float astVolume = g_astStreamVolume;
        s32 mixL = output[i * 2]     + (s32)(((1.0f - frac) * (float)s0L + frac * (float)s1L) * astVolume);
        s32 mixR = output[i * 2 + 1] + (s32)(((1.0f - frac) * (float)s0R + frac * (float)s1R) * astVolume);
        if (mixL >  32767) mixL =  32767;
        if (mixL < -32768) mixL = -32768;
        if (mixR >  32767) mixR =  32767;
        if (mixR < -32768) mixR = -32768;
        output[i * 2]     = (s16)mixL;
        output[i * 2 + 1] = (s16)mixR;

        g_astResamplePos += astStep;
        g_astPlayedSamples += astStep;
    }

    mutexUnlock(&g_astDecodeLock);
}

static void mixFrameToBuffer(s16* dst, u32 outFrames) {
    s16 mixFrameBuffer[NX_DMA_FRAME_SAMPLES * NX_AUDIO_CHANNELS];
    memset(mixFrameBuffer, 0, sizeof(mixFrameBuffer));

    bool dmaEnabled = false;
    AIDCallback callback = nullptr;
    u32 dmaFrames = 0;

    mutexLock(&g_audioStateLock);
    dmaEnabled = g_dmaEnabled;
    callback = g_dmaCallback;
    mutexUnlock(&g_audioStateLock);

    runDMACallbackIfNeeded(dmaEnabled, callback);

    mutexLock(&g_audioStateLock);
    if (!popDMAFrameLocked(mixFrameBuffer, &dmaFrames) &&
        g_dmaEnabled && g_dmaStartAddr && isValidDMALength(g_dmaLength)) {
        dmaFrames = g_dmaLength / (sizeof(s16) * NX_AUDIO_CHANNELS);
        if (dmaFrames > NX_DMA_FRAME_SAMPLES) {
            dmaFrames = NX_DMA_FRAME_SAMPLES;
        }
        memcpy(mixFrameBuffer, (const s16*)g_dmaStartAddr,
               dmaFrames * NX_AUDIO_CHANNELS * sizeof(s16));
    }
    mutexUnlock(&g_audioStateLock);
    (void)dmaFrames;

    PC_MixAST(mixFrameBuffer, NX_DMA_FRAME_SAMPLES);
    if (NXAuxAudio_Mix) {
        NXAuxAudio_Mix(mixFrameBuffer, NX_DMA_FRAME_SAMPLES);
    }

    const float srcStep = (float)NX_AUDIO_MIX_SAMPLE_RATE / (float)NX_AUDIO_DEVICE_SAMPLE_RATE;
    float srcPos = g_resamplePos;
    for (u32 i = 0; i < outFrames; i++) {
        int srcIdx = (int)srcPos;
        if (srcIdx < 0) srcIdx = 0;
        if (srcIdx >= NX_DMA_FRAME_SAMPLES - 1) srcIdx = NX_DMA_FRAME_SAMPLES - 1;

        int nextIdx = srcIdx + 1;
        if (nextIdx >= NX_DMA_FRAME_SAMPLES) nextIdx = NX_DMA_FRAME_SAMPLES - 1;

        float frac = srcPos - (float)srcIdx;

        s16 s0L = mixFrameBuffer[srcIdx * 2];
        s16 s0R = mixFrameBuffer[srcIdx * 2 + 1];
        s16 s1L = mixFrameBuffer[nextIdx * 2];
        s16 s1R = mixFrameBuffer[nextIdx * 2 + 1];

        s32 outL = (s32)((1.0f - frac) * (float)s0L + frac * (float)s1L);
        s32 outR = (s32)((1.0f - frac) * (float)s0R + frac * (float)s1R);
        if (outL > 32767) outL = 32767;
        if (outL < -32768) outL = -32768;
        if (outR > 32767) outR = 32767;
        if (outR < -32768) outR = -32768;

        dst[i * 2] = (s16)outL;
        dst[i * 2 + 1] = (s16)outR;

        srcPos += srcStep;
    }
    g_resamplePos = srcPos - (float)NX_DMA_FRAME_SAMPLES;
    if (g_resamplePos < 0.0f) g_resamplePos = 0.0f;

    if (g_nxAudioMuted.load(std::memory_order_acquire)) {
        memset(dst, 0, outFrames * NX_AUDIO_CHANNELS * sizeof(s16));
    }
}

static Result enqueueFilledBuffer(NXAudoBufferState* state) {
    if (!state || !state->samples) {
        rainfall::logging::error("audio", "refusing to enqueue null audout buffer");
        return 0;
    }

    u32 expected = NX_AUDIO_BUFFER_FREE;
    if (!state->queueState.compare_exchange_strong(expected, NX_AUDIO_BUFFER_FILLING,
            std::memory_order_acq_rel, std::memory_order_acquire)) {
        if (expected != NX_AUDIO_BUFFER_QUEUED) {
            rainfall::logging::warn("audio", "buffer state %u prevented enqueue", expected);
        }
        return 0;
    }

    const u32 outFrames = (NX_DMA_FRAME_SAMPLES * NX_AUDIO_DEVICE_SAMPLE_RATE) / NX_AUDIO_MIX_SAMPLE_RATE;
    mixFrameToBuffer(state->samples, outFrames);

    state->out.next = nullptr;
    state->out.buffer = state->samples;
    state->out.buffer_size = state->sampleCapacityBytes;
    state->out.data_offset = 0;
    state->out.data_size = outFrames * NX_AUDIO_CHANNELS * sizeof(s16);

    Result rc = audoutAppendAudioOutBuffer(&state->out);
    if (R_FAILED(rc)) {
        state->queueState.store(NX_AUDIO_BUFFER_FREE, std::memory_order_release);
        rainfall::logging::error("audio", "audoutAppendAudioOutBuffer failed: 0x%08X", rc);
        return rc;
    }

    state->queueState.store(NX_AUDIO_BUFFER_QUEUED, std::memory_order_release);
    return rc;
}

static void audioThreadMain(void* arg) {
    (void)arg;

    while (g_audioThreadRunning.load(std::memory_order_acquire)) {
        AudioOutBuffer* released = nullptr;
        u32 releasedCount = 0;
        Result rc = audoutWaitPlayFinish(&released, &releasedCount, NX_AUDIO_WAIT_TIMEOUT_NS);
        if (R_FAILED(rc)) {
            if (g_audioThreadRunning.load(std::memory_order_acquire)) {
                rainfall::logging::error("audio", "audoutWaitPlayFinish failed: 0x%08X", rc);
            }
            continue;
        }
        if (!g_audioThreadRunning.load(std::memory_order_acquire)) {
            break;
        }

        AudioOutBuffer* cur = released;
        for (u32 n = 0; n < releasedCount && cur != nullptr; n++) {
            AudioOutBuffer* next = cur->next;
            for (u32 i = 0; i < NX_AUDIO_BUFFER_COUNT; i++) {
                if (&g_buffers[i].out == cur) {
                    g_buffers[i].queueState.store(NX_AUDIO_BUFFER_FREE, std::memory_order_release);
                    enqueueFilledBuffer(&g_buffers[i]);
                    break;
                }
            }
            cur = next;
        }
    }
}

static bool initNxaudioOut() {
    Result rc = audoutInitialize();
    if (R_FAILED(rc)) {
        rainfall::logging::error("audio", "audoutInitialize failed: 0x%08X", rc);
        return false;
    }

    const size_t dataBytes = (size_t)((NX_DMA_FRAME_SAMPLES * NX_AUDIO_DEVICE_SAMPLE_RATE) / NX_AUDIO_MIX_SAMPLE_RATE) *
                             NX_AUDIO_CHANNELS * sizeof(s16);
    const size_t allocBytes = alignBufferSize(dataBytes);

    for (u32 i = 0; i < NX_AUDIO_BUFFER_COUNT; i++) {
        g_buffers[i].out = {};
        g_buffers[i].samples = nullptr;
        g_buffers[i].sampleCapacityBytes = 0;
        g_buffers[i].sampleCapacityBytes = allocBytes;
        g_buffers[i].samples = (s16*)allocAudioAligned(0x1000, allocBytes);
        g_buffers[i].queueState.store(NX_AUDIO_BUFFER_FREE, std::memory_order_relaxed);
        if (!g_buffers[i].samples) {
            rainfall::logging::error("audio", "failed to allocate audout buffer %u", i);
            for (u32 j = 0; j < i; j++) {
                free(g_buffers[j].samples);
                g_buffers[j].samples = nullptr;
            }
            audoutExit();
            return false;
        }
        memset(g_buffers[i].samples, 0, allocBytes);
    }

    rc = audoutStartAudioOut();
    if (R_FAILED(rc)) {
        rainfall::logging::error("audio", "audoutStartAudioOut failed: 0x%08X", rc);
        for (u32 i = 0; i < NX_AUDIO_BUFFER_COUNT; i++) {
            free(g_buffers[i].samples);
            g_buffers[i].samples = nullptr;
        }
        audoutExit();
        return false;
    }
    g_audoutStarted = true;
    return true;
}

static void cleanupNxaudioOut() {
    if (g_audoutStarted) {
        bool flushed = false;
        Result rc = audoutFlushAudioOutBuffers(&flushed);
        if (R_FAILED(rc)) {
            rainfall::logging::error("audio", "audoutFlushAudioOutBuffers failed during cleanup: 0x%08X", rc);
        }
        audoutStopAudioOut();
        g_audoutStarted = false;
    }
    resetQueuedBufferStates();
    for (u32 i = 0; i < NX_AUDIO_BUFFER_COUNT; i++) {
        free(g_buffers[i].samples);
        g_buffers[i].samples = nullptr;
        g_buffers[i].sampleCapacityBytes = 0;
    }
    audoutExit();
}
} // namespace rainfall::audio


namespace rainfall::audioengine {
bool init() {
    if (rainfall::audio::g_audioInitialized) {
        return true;
    }

    mutexInit(&rainfall::audio::g_audioStateLock);
    rmutexInit(&rainfall::audio::g_audioMixerLock);
    mutexInit(&rainfall::audio::g_astDecodeLock);

    if (!rainfall::audio::initNxaudioOut()) return false;

    mutexLock(&rainfall::audio::g_audioStateLock);
    rainfall::audio::resetMixerStateLocked();
    mutexUnlock(&rainfall::audio::g_audioStateLock);
    rainfall::audio::resetQueuedBufferStates();
    rainfall::audio::g_audioInitialized = true;
    return true;
}

void reset() {
    if (!rainfall::audio::g_audioInitialized) {
        return;
    }

    rainfall::audio::stopAudioThreadIfRunning();

    mutexLock(&rainfall::audio::g_audioStateLock);
    rainfall::audio::g_audioRunning = false;
    rainfall::audio::resetMixerStateLocked();
    mutexUnlock(&rainfall::audio::g_audioStateLock);

    rainfall::audio::cleanupNxaudioOut();
    PC_StopAST(0);

    rainfall::audio::g_audioInitialized = false;
}

AIDCallback setDMACallback(AIDCallback callback) {
    mutexLock(&rainfall::audio::g_audioStateLock);
    AIDCallback old = rainfall::audio::g_dmaCallback;
    rainfall::audio::g_dmaCallback = callback;
    mutexUnlock(&rainfall::audio::g_audioStateLock);
    return old;
}

void setDMATarget(uintptr_t start_addr, u32 length) {
    mutexLock(&rainfall::audio::g_audioStateLock);
    rainfall::audio::g_dmaStartAddr = start_addr;
    rainfall::audio::g_dmaLength = length;
    if (rainfall::audio::g_inDMACallback.load(std::memory_order_acquire) && start_addr && rainfall::audio::isValidDMALength(length)) {
        u32 frames = length / (sizeof(s16) * NX_AUDIO_CHANNELS);
        rainfall::audio::pushDMAFrameLocked((const s16*)start_addr, frames);
    } else if (rainfall::audio::g_inDMACallback.load(std::memory_order_acquire)) {
        if (length != 0 && !rainfall::audio::isValidDMALength(length)) {
            rainfall::logging::warn("audio", "ignoring DMA update with misaligned length %u", length);
        }
    }
    mutexUnlock(&rainfall::audio::g_audioStateLock);
}

bool dmaEnabled() {
    mutexLock(&rainfall::audio::g_audioStateLock);
    bool enabled = rainfall::audio::g_dmaEnabled;
    mutexUnlock(&rainfall::audio::g_audioStateLock);
    return enabled;
}

void startDMA() {
    if (!rainfall::audio::g_audioInitialized || !rainfall::audio::g_audoutStarted) {
        rainfall::logging::error("audio", "audioengine::startDMA called before audio initialization");
        return;
    }

    mutexLock(&rainfall::audio::g_audioStateLock);
    const bool alreadyRunning = rainfall::audio::g_dmaEnabled && rainfall::audio::g_audioThreadCreated;
    if (alreadyRunning) {
        mutexUnlock(&rainfall::audio::g_audioStateLock);
        return;
    }
    rainfall::audio::g_dmaEnabled = true;
    rainfall::audio::g_audioRunning = true;
    rainfall::audio::clearDMAQueueLocked();
    mutexUnlock(&rainfall::audio::g_audioStateLock);

    for (u32 i = 0; i < NX_AUDIO_BUFFER_COUNT; i++) {
        enqueueFilledBuffer(&rainfall::audio::g_buffers[i]);
    }

    if (!rainfall::audio::g_audioThreadCreated) {
        Result rc = threadCreate(&rainfall::audio::g_audioThread, rainfall::audio::audioThreadMain, nullptr, nullptr, NX_AUDIO_THREAD_STACK_SIZE, NX_AUDIO_THREAD_PRIO, NX_AUDIO_THREAD_CORE);
        if (R_SUCCEEDED(rc)) {
            rainfall::audio::nxThreadSetCoreMask(rainfall::audio::g_audioThread.handle, NX_AUDIO_THREAD_CORE);
            rainfall::audio::g_audioThreadRunning.store(true, std::memory_order_release);
            if (R_FAILED(threadStart(&rainfall::audio::g_audioThread))) {
                rainfall::audio::g_audioThreadRunning.store(false, std::memory_order_release);
                threadClose(&rainfall::audio::g_audioThread);
                rainfall::logging::error("audio", "threadStart failed");
            } else {
                rainfall::audio::g_audioThreadCreated = true;
            }
        } else {
            rainfall::logging::error("audio", "threadCreate failed: 0x%08X", rc);
        }
    }
}

void stopDMA() {
    mutexLock(&rainfall::audio::g_audioStateLock);
    rainfall::audio::g_dmaEnabled = false;
    rainfall::audio::g_audioRunning = false;
    rainfall::audio::clearDMAQueueLocked();
    mutexUnlock(&rainfall::audio::g_audioStateLock);

    rainfall::audio::stopAudioThreadIfRunning();

    bool flushed = false;
    Result rc = audoutFlushAudioOutBuffers(&flushed);
    if (R_FAILED(rc)) {
        rainfall::logging::error("audio", "audoutFlushAudioOutBuffers failed: 0x%08X", rc);
    }
    rainfall::audio::resetQueuedBufferStates();
    mutexLock(&rainfall::audio::g_audioStateLock);
    rainfall::audio::g_resamplePos = 0.0f;
    mutexUnlock(&rainfall::audio::g_audioStateLock);
}

uintptr_t getDMAStartAddr() {
    mutexLock(&rainfall::audio::g_audioStateLock);
    uintptr_t addr = rainfall::audio::g_dmaStartAddr;
    mutexUnlock(&rainfall::audio::g_audioStateLock);
    return addr;
}
u32 getDMALength() {
    mutexLock(&rainfall::audio::g_audioStateLock);
    u32 length = rainfall::audio::g_dmaLength;
    mutexUnlock(&rainfall::audio::g_audioStateLock);
    return length;
}
bool isInitialized() { return rainfall::audio::g_audioInitialized; }
bool isRunning() { return rainfall::audio::g_audioRunning; }
void setSampleRate(u32 rate) {
    mutexLock(&rainfall::audio::g_audioStateLock);
    rainfall::audio::g_dspSampleRate = rate;
    mutexUnlock(&rainfall::audio::g_audioStateLock);
}
u32 getSampleRate() {
    mutexLock(&rainfall::audio::g_audioStateLock);
    u32 rate = rainfall::audio::g_dspSampleRate;
    mutexUnlock(&rainfall::audio::g_audioStateLock);
    return rate;
}
} // namespace rainfall::audioengine


void PC_GetAudioStatus(bool* initialized, bool* running, int* activeVoices) {
    *initialized = rainfall::audio::g_audioInitialized;
    *running = rainfall::audio::g_audioRunning;
    *activeVoices = 0;
}

u32 PC_PlayAST(const char* filename, bool loop) {
    FILE* newFile = fopen(filename, "rb");
    if (!newFile) {
        rainfall::logging::error("audio", "PC_PlayAST: fopen failed for '%s'", filename);
        return 0;
    }

    u8 headerData[0x40];
    if (fread(headerData, 1, 0x40, newFile) != 0x40) {
        fclose(newFile);
        return 0;
    }

    rainfall::audio::ASTHeader newHeader = {};
    newHeader.magic        = ((u32)headerData[0x00] << 24) | ((u32)headerData[0x01] << 16) | ((u32)headerData[0x02] << 8) | headerData[0x03];
    newHeader.fileSize     = ((u32)headerData[0x04] << 24) | ((u32)headerData[0x05] << 16) | ((u32)headerData[0x06] << 8) | headerData[0x07];
    newHeader.format       = headerData[0x09];
    newHeader.channels     = ((u16)headerData[0x0C] << 8)  | headerData[0x0D];
    newHeader.sampleRate   = ((u32)headerData[0x10] << 24) | ((u32)headerData[0x11] << 16) | ((u32)headerData[0x12] << 8) | headerData[0x13];
    newHeader.totalSamples = ((u32)headerData[0x14] << 24) | ((u32)headerData[0x15] << 16) | ((u32)headerData[0x16] << 8) | headerData[0x17];
    newHeader.blockSize    = ((u32)headerData[0x20] << 24) | ((u32)headerData[0x21] << 16) | ((u32)headerData[0x22] << 8) | headerData[0x23];

    if (newHeader.magic != 0x5354524D) {
        fclose(newFile);
        return 0;
    }

    mutexLock(&rainfall::audio::g_astDecodeLock);

    if (rainfall::audio::g_astFile) {
        fclose(rainfall::audio::g_astFile);
    }
    rainfall::audio::g_astFile         = newFile;
    rainfall::audio::g_astHeader       = newHeader;
    snprintf(rainfall::audio::g_astPath, sizeof(rainfall::audio::g_astPath), "%s", filename);
    rainfall::audio::g_astPlayedSamples = 0.0;
    rainfall::audio::g_astLooping      = loop;
    rainfall::audio::g_astCurrentBlock = 0;
    rainfall::audio::g_astDecodePos    = 0;
    rainfall::audio::g_astDecodeLen    = 0;
    rainfall::audio::g_astResamplePos  = 0.0f;
    rainfall::audio::g_astAdpcmL       = {0, 0, 0};
    rainfall::audio::g_astAdpcmR       = {0, 0, 0};
    rainfall::audio::g_astPlaying      = true;
    rainfall::audio::g_astStreamVolume = 1.0f;
    rainfall::audio::g_astOwner        = ++rainfall::audio::g_astTokenCounter;
    rainfall::audio::decodeNextASTBlock();

    mutexUnlock(&rainfall::audio::g_astDecodeLock);
    return rainfall::audio::g_astOwner;
}

void PC_StopAST(u32 token) {
    if (token != 0 && token != rainfall::audio::g_astOwner) return;
    mutexLock(&rainfall::audio::g_astDecodeLock);
    rainfall::audio::g_astPlaying = false;
    if (rainfall::audio::g_astFile) {
        fclose(rainfall::audio::g_astFile);
        rainfall::audio::g_astFile = nullptr;
    }
    rainfall::audio::g_astDecodePos    = 0;
    rainfall::audio::g_astDecodeLen    = 0;
    rainfall::audio::g_astResamplePos  = 0.0f;
    rainfall::audio::g_astOwner        = 0;
    mutexUnlock(&rainfall::audio::g_astDecodeLock);
}

bool PC_IsASTPlaying() { return rainfall::audio::g_astPlaying; }

bool PC_GetASTPosition(PCASTPosition* out) {
    if (!out) return false;
    mutexLock(&rainfall::audio::g_astDecodeLock);
    const bool playing = rainfall::audio::g_astPlaying;
    if (playing) {
        out->token         = rainfall::audio::g_astOwner;
        out->sampleRate    = rainfall::audio::g_astHeader.sampleRate;
        out->totalSamples  = rainfall::audio::g_astHeader.totalSamples;
        out->playedSamples = (u64)rainfall::audio::g_astPlayedSamples;
        snprintf(out->path, sizeof(out->path), "%s", rainfall::audio::g_astPath);
    }
    mutexUnlock(&rainfall::audio::g_astDecodeLock);
    return playing;
}

bool PC_SeekAST(u32 token, u64 sample) {
    if (token != 0 && token != rainfall::audio::g_astOwner) return false;
    mutexLock(&rainfall::audio::g_astDecodeLock);
    const bool sought = rainfall::audio::astSeekToSample(sample);
    mutexUnlock(&rainfall::audio::g_astDecodeLock);
    return sought;
}

void PC_SetASTVolume(u32 token, float volume) {
    if (token != 0 && token != rainfall::audio::g_astOwner) return;
    if (volume < 0.0f) volume = 0.0f;
    if (volume > 1.0f) volume = 1.0f;
    rainfall::audio::g_astStreamVolume = volume;
}

void PC_FadeOutAST(u32 token, u16 directRelease) {
    if (token != 0 && token != rainfall::audio::g_astOwner) return;
    if (!rainfall::audio::g_astPlaying) return;
    PC_StopAST(0);
}

void PC_PauseAST(bool paused) {
    (void)paused;
}

void rainfall::audio::shutdown() {
    if (g_audioInitialized) {
        rainfall::audioengine::reset();
    } else {
        mutexLock(&g_audioStateLock);
        resetMixerStateLocked();
        mutexUnlock(&g_audioStateLock);
        PC_StopAST(0);
    }
}

void rainfall::audio::setMuted(bool muted) {
    g_nxAudioMuted.store(muted, std::memory_order_release);
}

bool rainfall::audio::isMuted() {
    return g_nxAudioMuted.load(std::memory_order_acquire);
}


namespace rainfall {
class AudioBackendNX final : public IRFAudioBackend {
public:
    AudioBackendNX() {
        kind = audio::BackendKind::Nx;
        name = "nx";
    }

    int submitPCM(const s16*, int, int, float, bool) override { return -1; }
    int submitPCMPanned(const s16*, int, int, float, float, bool) override { return -1; }
    void setPCMPan(int, float) override {}
    int getFreePCMStreams() override { return 0; }
    void stopPCM(int) override {}
    void setPCMVolume(int, float) override {}
    bool isPCMPlaying(int) override { return false; }
    void stopAllPCM() override {}

    int addPCMSource(PCPCMSourceFn, void*) override { return -1; }
    void removePCMSource(int) override {}
    void setPCMSourceVolume(int, float) override {}

    int getQueuedAudioFrames() override { return 0; }
};
} // namespace rainfall

namespace rainfall::audio {
static rainfall::AudioBackendNX s_audioBackend;
} // namespace rainfall::audio


IRFAudioBackend* rainfall::audio::backendCreateNX() {
    return &s_audioBackend;
}
