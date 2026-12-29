#include "rainfall/log.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>

#include <atomic>
#include <mutex>

#if HAS_SDL3
#include <SDL3/SDL.h>
#endif

#ifdef _WIN32
extern "C" unsigned int __stdcall timeBeginPeriod(unsigned int uPeriod);
extern "C" unsigned int __stdcall timeEndPeriod(unsigned int uPeriod);
#else
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <ctime>
#endif

#include "dolphin/types.h"
#include "dolphin/ai.h"
#include "dolphin/dsp.h"
#include "dolphin/ar.h"

#include "rainfall/platform/pc.h"
#include "rainfall/audio/audio.h"
#include "audio_engine_pc.h"
#include "rainfall/audio/audio_sdl_device.h"

void PC_MixAST(s16* output, int numSamples);
void PC_StopAST(u32 token);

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

#define PC_AUDIO_SAMPLE_RATE    32000
#define PC_AUDIO_CHANNELS       2

#define PC_AUDIO_PREROLL_FRAMES 1024
#define PC_AUDIO_MIN_QUEUE_FRAMES 256

// Override with a PC_DMA_FRAME_SAMPLES compile definition
#ifndef PC_DMA_FRAME_SAMPLES
#define PC_DMA_FRAME_SAMPLES    560
#endif

#define PC_AUDIO_MAX_CATCH_UP_PUMPS 4
#define PC_AUDIO_MAX_QUEUE_FRAMES (PC_AUDIO_PREROLL_FRAMES + PC_AUDIO_MAX_CATCH_UP_PUMPS * PC_DMA_FRAME_SAMPLES)
} // namespace rainfall::audio


extern "C" u32 pcGetCurrentFrame();
namespace rainfall::audio {
static bool g_audioInitialized = false;
static bool g_audioRunning = false;
static AIDCallback g_dmaCallback = nullptr;
static u32 g_dspSampleRate = AI_SAMPLERATE_48KHZ;

static uintptr_t g_dmaStartAddr = 0;
static u32 g_dmaLength = 0;
static bool g_dmaEnabled = false;
} // namespace rainfall::audio


namespace rainfall::audio {
static void pcmMixInto(s16* output, int numStereoFrames);

#if HAS_SDL3
static SDL_Mutex* g_astDecodeLock = nullptr;
static SDL_Thread* g_astThread = nullptr;
static SDL_AudioStream* g_astOutputStream = nullptr;
static SDL_AtomicInt g_dmaEnabledAtomic;
static SDL_Mutex* g_audioPumpMutex = nullptr;
static SDL_Condition* g_audioPumpCond = nullptr;
#endif

static std::atomic<bool> g_inDMACallback{false};

static std::mutex g_audioThreadMutex;
static SDL_Thread* g_audioThread = nullptr;
static std::atomic<bool> g_audioThreadRunning{false};
static std::atomic<uintptr_t> g_audioThreadGeneration{0};

static void stopAudioThread() {
    SDL_Thread* threadToWait = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_audioThreadMutex);
        g_audioThreadRunning.store(false, std::memory_order_release);
        g_audioThreadGeneration.fetch_add(1, std::memory_order_acq_rel);
        if (g_audioThread) {
            if (SDL_GetThreadID(g_audioThread) != SDL_GetCurrentThreadID()) {
                threadToWait = g_audioThread;
            } else {
                SDL_DetachThread(g_audioThread);
            }
            g_audioThread = nullptr;
        }
    }
    if (threadToWait) {
        SDL_WaitThread(threadToWait, nullptr);
    }
}

static void audioShutdownAtExit() {
    rainfall::audio::shutdown();
}

static std::recursive_mutex g_audioMixerMutex;
} // namespace rainfall::audio


void rainfall::audio::mixerLock() {
    g_audioMixerMutex.lock();
}

void rainfall::audio::mixerUnlock() {
    g_audioMixerMutex.unlock();
}

namespace rainfall::audio {
static bool initSDLAudio() {
    static bool registeredAtExit = false;
    if (!registeredAtExit) {
        atexit(audioShutdownAtExit);
        registeredAtExit = true;
    }
    return rainfall::audio::sdlDeviceOpen(PC_AUDIO_SAMPLE_RATE, PC_AUDIO_CHANNELS);
}

static void pushAudioToSDL(s16* data, int numStereoFrames) {
    static const s16 silence[PC_AUDIO_PREROLL_FRAMES * PC_AUDIO_CHANNELS] = {};
    int queued = rainfall::audio::sdlDeviceGetQueuedFrames();
    if (queued < PC_AUDIO_MIN_QUEUE_FRAMES) {
        rainfall::audio::sdlDevicePush(silence, PC_AUDIO_PREROLL_FRAMES - queued);
    }
    if (rainfall::audio::isMuted()) {
        memset(data, 0, numStereoFrames * PC_AUDIO_CHANNELS * sizeof(s16));
    }
    rainfall::audio::sdlDevicePush(data, numStereoFrames);
}
} // namespace rainfall::audio


int PC_GetQueuedAudioFrames() {
    return rainfall::audio::sdlDeviceGetQueuedFrames();
}

namespace rainfall::audio {
static int SDLCALL audioThreadProc(void* param) {
    const uintptr_t myGen = reinterpret_cast<uintptr_t>(param);
    auto stillRunning = [myGen]() {
        return g_audioThreadRunning.load(std::memory_order_acquire) &&
               g_audioThreadGeneration.load(std::memory_order_acquire) == myGen;
    };

    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_TIME_CRITICAL);

#ifdef _WIN32
    timeBeginPeriod(1);
#else
    {
        struct sched_param sp = {};
        sp.sched_priority = sched_get_priority_min(SCHED_FIFO) + 1;
        if (pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) != 0) {
            sp.sched_priority = sched_get_priority_min(SCHED_RR);
            if (pthread_setschedparam(pthread_self(), SCHED_RR, &sp) != 0) {
                setpriority(PRIO_PROCESS, 0, -10);
            }
        }
    }
#endif

    Uint64 dmaIntervalTicks;
    {
        Uint64 freq = SDL_GetPerformanceFrequency();
        dmaIntervalTicks = freq * PC_DMA_FRAME_SAMPLES / PC_AUDIO_SAMPLE_RATE;
    }

    Uint64 nextPump = SDL_GetPerformanceCounter();

    static s16 astBuf[PC_DMA_FRAME_SAMPLES * PC_AUDIO_CHANNELS];

    while (stillRunning() && SDL_WasInit(SDL_INIT_AUDIO)) {
        Uint64 now = SDL_GetPerformanceCounter();

        int pumps = 0;
        while (stillRunning() && now >= nextPump && pumps < PC_AUDIO_MAX_CATCH_UP_PUMPS) {
            nextPump += dmaIntervalTicks;
            pumps++;

            if (rainfall::audio::sdlDeviceGetQueuedFrames() >= PC_AUDIO_MAX_QUEUE_FRAMES) {
                continue;
            }

            if (SDL_GetAtomicInt(&g_dmaEnabledAtomic) && g_dmaCallback) {
                const bool gated = PC_BeginInterruptCallback() != FALSE;
                g_inDMACallback.store(true, std::memory_order_release);
                {
                    std::lock_guard<std::recursive_mutex> mixerLock(g_audioMixerMutex);
                    g_dmaCallback();
                }
                g_inDMACallback.store(false, std::memory_order_release);
                if (gated) {
                    PC_EndInterruptCallback();
                }
                if (stillRunning() && SDL_GetAtomicInt(&g_dmaEnabledAtomic) && g_dmaStartAddr && g_dmaLength) {
                    s16* dmaData = (s16*)g_dmaStartAddr;
                    u32 numStereoFrames = g_dmaLength / (sizeof(s16) * 2);
                    if (numStereoFrames > 0 && numStereoFrames <= 1024) {
                        s16 outBuf[2048];
                        for (u32 i = 0; i < numStereoFrames; i++) {
                            outBuf[i * 2]     = dmaData[i * 2];
                            outBuf[i * 2 + 1] = dmaData[i * 2 + 1];
                        }
                        PC_MixAST(outBuf, (int)numStereoFrames);
                        pcmMixInto(outBuf, (int)numStereoFrames);
                        pushAudioToSDL(outBuf, (int)numStereoFrames);
                    }
                }
            } else if (!g_astThread) {
                memset(astBuf, 0, sizeof(astBuf));
                PC_MixAST(astBuf, PC_DMA_FRAME_SAMPLES);
                pcmMixInto(astBuf, PC_DMA_FRAME_SAMPLES);
                pushAudioToSDL(astBuf, PC_DMA_FRAME_SAMPLES);
            }
        }

        if (!stillRunning()) {
            break;
        }

        if (now >= nextPump) {
            nextPump = now + dmaIntervalTicks;
        }

#if HAS_SDL3
        now = SDL_GetPerformanceCounter();
        if (now < nextPump) {
            Uint64 freq = SDL_GetPerformanceFrequency();
            Uint64 waitTicks = nextPump - now;
            Sint32 waitMs = (Sint32)((waitTicks * 1000) / freq);
            if (waitMs < 1)
                waitMs = 1;
            if (waitMs > 10)
                waitMs = 10;
            SDL_Delay((Uint32)waitMs);
        }
#elif defined(_WIN32)
        SDL_Delay(1);
#else
        {
            struct timespec ts = { 0, 500000 };
            clock_nanosleep(CLOCK_MONOTONIC, 0, &ts, nullptr);
        }
#endif
    }

#ifdef _WIN32
    timeEndPeriod(1);
#endif
    return 0;
}

} // namespace rainfall::audio

void PC_GetAudioStatus(bool* initialized, bool* running, int* activeVoices) {
    *initialized = rainfall::audio::g_audioInitialized;
    *running = rainfall::audio::g_audioRunning;
    *activeVoices = 0;
}

namespace rainfall::audio {
} // namespace rainfall::audio



namespace rainfall::audioengine {
bool init() {
#if HAS_SDL3
    if (!rainfall::audio::g_astDecodeLock) {
        rainfall::audio::g_astDecodeLock = SDL_CreateMutex();
    }
    if (!rainfall::audio::g_audioPumpMutex) {
        rainfall::audio::g_audioPumpMutex = SDL_CreateMutex();
    }
    if (!rainfall::audio::g_audioPumpCond) {
        rainfall::audio::g_audioPumpCond = SDL_CreateCondition();
    }
    if (!rainfall::audio::sdlDeviceIsOpen()) {
        if (!rainfall::audio::initSDLAudio()) {
            return false;
        }
    }
#endif

    rainfall::audio::g_audioInitialized = true;
    return true;
}

void reset() {
    rainfall::audio::stopAudioThread();
    rainfall::audio::sdlDeviceClear();
    rainfall::audio::g_audioInitialized = false;
    rainfall::audio::g_audioRunning = false;
}

bool isInitialized() {
    return rainfall::audio::g_audioInitialized;
}

bool isRunning() {
    return rainfall::audio::g_audioRunning;
}

void startDMA() {
    SDL_SetAtomicInt(&rainfall::audio::g_dmaEnabledAtomic, 1);
    rainfall::audio::g_dmaEnabled = true;
    rainfall::audio::g_audioRunning = true;
    std::lock_guard<std::mutex> lock(rainfall::audio::g_audioThreadMutex);
    if (!rainfall::audio::g_audioThread) {
        const uintptr_t gen = rainfall::audio::g_audioThreadGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;
        rainfall::audio::g_audioThreadRunning.store(true, std::memory_order_release);
        rainfall::audio::g_audioThread = SDL_CreateThread(
            rainfall::audio::audioThreadProc, "AudioThread", reinterpret_cast<void*>(gen));
        if (!rainfall::audio::g_audioThread) {
            rainfall::audio::g_audioThreadRunning.store(false, std::memory_order_release);
        }
    }
}

void stopDMA() {
    rainfall::audio::stopAudioThread();
    SDL_SetAtomicInt(&rainfall::audio::g_dmaEnabledAtomic, 0);
    rainfall::audio::g_dmaEnabled = false;
    rainfall::audio::g_audioRunning = false;
    rainfall::audio::sdlDeviceClear();
}

bool dmaEnabled() {
    return rainfall::audio::g_dmaEnabled;
}

void setDMATarget(uintptr_t startAddr, u32 length) {
    rainfall::audio::g_dmaStartAddr = startAddr;
    rainfall::audio::g_dmaLength = length;
}

uintptr_t getDMAStartAddr() {
    return rainfall::audio::g_dmaStartAddr;
}

u32 getDMALength() {
    return rainfall::audio::g_dmaLength;
}

AIDCallback setDMACallback(AIDCallback callback) {
    AIDCallback old = rainfall::audio::g_dmaCallback;
    rainfall::audio::g_dmaCallback = callback;
    return old;
}

void setSampleRate(u32 rate) {
    rainfall::audio::g_dspSampleRate = rate;
}

u32 getSampleRate() {
    return rainfall::audio::g_dspSampleRate;
}
} // namespace rainfall::audioengine


void rainfall::audio::setMuted(bool muted) {
    rainfall::audio::sdlDeviceSetMuted(muted);
}

bool rainfall::audio::isMuted() {
    return rainfall::audio::sdlDeviceGetMuted();
}

// TODO: currently called via extern "C" in host.
extern "C" int pcAudioGetMuted() {
    return rainfall::audio::isMuted() ? 1 : 0;
}

extern "C" void pcAudioSetMuted(int muted) {
    rainfall::audio::setMuted(muted != 0);
}

namespace rainfall::audio {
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

struct ASTBlockHeader {
    u32 magic;
    u32 blockSize;
    u8 coeffL[8];
    u8 coeffR[8];
    u8 padding[48];
};

static FILE* g_astFile = nullptr;
static ASTHeader g_astHeader;
static bool g_astPlaying = false;
static u32 g_astTokenCounter = 0;
static u32 g_astOwner = 0;
static volatile bool g_astPaused = false;
static bool g_astLooping = true;
static u32 g_astCurrentBlock = 0;
static u32 g_astTotalBlocks = 0;
static s16 g_astDecodeBuffer[65536 + 4];
static u32 g_astDecodePos = 0;
static u32 g_astDecodeLen = 0;
static ADPCMState g_astAdpcmL;
static ADPCMState g_astAdpcmR;
static u32 g_astLoopStart = 0;
static u32 g_astLoopEnd = 0;
static u32 g_astBlockSamples = 0;
static u32 g_astBlockStartSample = 0;
static bool g_astLoopPending = false;
static bool g_astEndPending = false;
static char g_astPath[512] = {};
static u64 g_astFramesSubmitted = 0;
static u32 g_astSeekSerial = 0;

static volatile float g_astFadeVolume = 1.0f;
static volatile int   g_astFadeSamplesRemaining = 0;
static float          g_astFadeStep = 0.0f;
static volatile float g_astStreamVolume = 1.0f;
static const int PC_AST_MAX_CHANNELS = 8;
static const float PC_AST_MASTER_GAIN = 0.5f;
static volatile float g_astChannelVolume[PC_AST_MAX_CHANNELS] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};

static void astMixFrame(const s16* frame, int channels, float* outL, float* outR) {
    float l = 0.0f;
    float r = 0.0f;
    if (channels == 1) {
        l = r = frame[0] * g_astChannelVolume[0];
    } else {
        for (int c = 0; c < channels && c < PC_AST_MAX_CHANNELS; c++) {
            const float v = frame[c] * g_astChannelVolume[c];
            if (c & 1) {
                r += v;
            } else {
                l += v;
            }
        }
    }
    *outL = l;
    *outR = r;
}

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

static bool astSeekToBlock(u32 block) {
    if (g_astBlockSamples == 0) return false;
    long offset = (long)(0x40 + (long)block * (long)(g_astHeader.blockSize * g_astHeader.channels + 32));
    if (fseek(g_astFile, offset, SEEK_SET) != 0) return false;
    g_astCurrentBlock = block;
    g_astBlockStartSample = block * g_astBlockSamples;
    return true;
}

static bool astReadBlockStartHistory(u32 block, s16* yn1L, s16* yn2L, s16* yn1R, s16* yn2R) {
    *yn1L = 0;
    *yn2L = 0;
    *yn1R = 0;
    *yn2R = 0;

    if (block == 0) return true;

    long offset = (long)(0x40 + (long)(block - 1) * (long)(g_astHeader.blockSize * g_astHeader.channels + 32));
    if (fseek(g_astFile, offset, SEEK_SET) != 0) return false;

    u8 hdr[32];
    if (fread(hdr, 1, 32, g_astFile) != 32) return false;
    if (hdr[0] != 'B' || hdr[1] != 'L' || hdr[2] != 'C' || hdr[3] != 'K') return false;

    *yn1L = (s16)((hdr[8]  << 8) | hdr[9]);
    *yn2L = (s16)((hdr[10] << 8) | hdr[11]);
    if (g_astHeader.channels == 2) {
        *yn1R = (s16)((hdr[12] << 8) | hdr[13]);
        *yn2R = (s16)((hdr[14] << 8) | hdr[15]);
    }
    return true;
}

static bool decodeNextASTBlock() {
    if (!g_astFile || !g_astPlaying) return false;

    if (g_astEndPending) {
        g_astPlaying = false;
        return false;
    }

    bool loopSeek = false;
    s16 loopYn1L = 0, loopYn2L = 0, loopYn1R = 0, loopYn2R = 0;
    if (g_astLoopPending) {
        g_astLoopPending = false;
        u32 loopBlock = (g_astBlockSamples != 0) ? (g_astLoopStart / g_astBlockSamples) : 0;
        if (g_astBlockSamples == 0
            || !astReadBlockStartHistory(loopBlock, &loopYn1L, &loopYn2L, &loopYn1R, &loopYn2R)
            || !astSeekToBlock(loopBlock)) {
            g_astPlaying = false;
            return false;
        }
        loopSeek = true;
    }

    u8 blockHeader[32];
    if (fread(blockHeader, 1, 32, g_astFile) != 32) {
        if (g_astLooping) {
            u32 restartBlock = (g_astBlockSamples != 0) ? (g_astLoopStart / g_astBlockSamples) : 0;
            if (!astReadBlockStartHistory(restartBlock, &loopYn1L, &loopYn2L, &loopYn1R, &loopYn2R)
                || !astSeekToBlock(restartBlock)) {
                fseek(g_astFile, 0x40, SEEK_SET);
                g_astCurrentBlock = 0;
                g_astBlockStartSample = 0;
                g_astAdpcmL = {0, 0, 0};
                g_astAdpcmR = {0, 0, 0};
            } else {
                loopSeek = true;
            }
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

    u32 perChannelBytes = ((u32)blockHeader[4] << 24) | ((u32)blockHeader[5] << 16) | ((u32)blockHeader[6] << 8) | blockHeader[7];
    u32 totalAudioBytes = perChannelBytes * g_astHeader.channels;

    if (loopSeek) {
        g_astAdpcmL.yn1 = loopYn1L;
        g_astAdpcmL.yn2 = loopYn2L;
        g_astAdpcmR.yn1 = loopYn1R;
        g_astAdpcmR.yn2 = loopYn2R;
    } else if (g_astCurrentBlock == 0) {
        g_astAdpcmL.yn1 = 0;
        g_astAdpcmL.yn2 = 0;
        g_astAdpcmR.yn1 = 0;
        g_astAdpcmR.yn2 = 0;
    }

    if (totalAudioBytes > 65536) {
        g_astPlaying = false;
        return false;
    }

    static u8 blockData[65536];
    if (fread(blockData, 1, totalAudioBytes, g_astFile) != totalAudioBytes) {
        g_astPlaying = false;
        return false;
    }

    u32 bytesPerChannel = perChannelBytes;
    u32 samplesPerChannel;

    if (g_astHeader.format == 0) {
        samplesPerChannel = (bytesPerChannel * 16) / 9;
        if (samplesPerChannel > 32768) samplesPerChannel = 32768;

        decodeAFCADPCM(blockData, g_astDecodeBuffer, samplesPerChannel, &g_astAdpcmL, g_astHeader.channels);

        if (g_astHeader.channels == 2) {
            decodeAFCADPCM(blockData + bytesPerChannel, g_astDecodeBuffer + 1, samplesPerChannel, &g_astAdpcmR, 2);
        }
    } else {
        samplesPerChannel = bytesPerChannel / 2;
        if (samplesPerChannel > 16384) samplesPerChannel = 16384;

        const u32 channels = g_astHeader.channels < PC_AST_MAX_CHANNELS ? g_astHeader.channels : PC_AST_MAX_CHANNELS;
        for (u32 i = 0; i < samplesPerChannel; i++) {
            for (u32 c = 0; c < channels; c++) {
                const u32 offset = bytesPerChannel * c + i * 2;
                g_astDecodeBuffer[i * g_astHeader.channels + c] = (s16)((blockData[offset] << 8) | blockData[offset + 1]);
            }
        }
    }

    u32 blockStartSample = g_astBlockStartSample;
    u32 skipSamples = 0;
    if (loopSeek && g_astLoopStart > blockStartSample) {
        skipSamples = g_astLoopStart - blockStartSample;
        if (skipSamples > samplesPerChannel) skipSamples = samplesPerChannel;
    }

    u32 outSamples = samplesPerChannel;
    u32 endSample = g_astLooping ? g_astLoopEnd : g_astHeader.totalSamples;
    if (endSample > blockStartSample && blockStartSample + samplesPerChannel >= endSample) {
        outSamples = endSample - blockStartSample;
        if (g_astLooping) {
            g_astLoopPending = true;
        } else {
            g_astEndPending = true;
        }
    }

    if (outSamples <= skipSamples) {
        g_astPlaying = false;
        return false;
    }

    g_astBlockStartSample = blockStartSample + samplesPerChannel;
    g_astDecodePos = skipSamples * g_astHeader.channels;
    g_astDecodeLen = outSamples * g_astHeader.channels;
    g_astCurrentBlock++;

    return true;
}

static bool astSeekToSample(u64 sample) {
    if (!g_astFile || !g_astPlaying || g_astBlockSamples == 0) return false;

    const u32 endSample = g_astLooping ? g_astLoopEnd : g_astHeader.totalSamples;
    if (sample >= endSample) return false;

    const u32 block = (u32)(sample / g_astBlockSamples);
    s16 yn1L = 0, yn2L = 0, yn1R = 0, yn2R = 0;
    if (!astReadBlockStartHistory(block, &yn1L, &yn2L, &yn1R, &yn2R) || !astSeekToBlock(block)) {
        g_astPlaying = false;
        return false;
    }

    g_astAdpcmL = {yn1L, yn2L, 0};
    g_astAdpcmR = {yn1R, yn2R, 0};
    g_astLoopPending = false;
    g_astEndPending = false;
    g_astDecodePos = 0;
    g_astDecodeLen = 0;
    if (!decodeNextASTBlock()) return false;

    const u32 skipValues = (u32)(sample - (u64)block * g_astBlockSamples) * g_astHeader.channels;
    g_astDecodePos = skipValues < g_astDecodeLen ? skipValues : g_astDecodeLen;
    g_astFramesSubmitted = sample;
    g_astSeekSerial++;
#if HAS_SDL3
    if (g_astOutputStream) {
        SDL_ClearAudioStream(g_astOutputStream);
    }
#endif
    return true;
}
} // namespace rainfall::audio



#if HAS_SDL3
namespace rainfall::audio {
static int SDLCALL astPlaybackThreadProc(void* param) {
    (void)param;

    if (!SDL_WasInit(SDL_INIT_AUDIO)) {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            g_astPlaying = false;
            return 1;
        }
    }

    SDL_AudioSpec spec = {};
    spec.format = SDL_AUDIO_S16LE;
    spec.channels = 2;
    spec.freq = (int)g_astHeader.sampleRate;

    SDL_AudioStream* astStream = SDL_OpenAudioDeviceStream(
        SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!astStream) {
        rainfall::logging::error("audio", "AST stream open failed: %s", SDL_GetError());
        g_astPlaying = false;
        return 1;
    }

    SDL_LockMutex(g_astDecodeLock);
    g_astOutputStream = astStream;
    if (!g_astPaused) {
        SDL_ResumeAudioStreamDevice(astStream);
    }
    SDL_UnlockMutex(g_astDecodeLock);

    bool fadeDone = false;
    while (g_astPlaying && !fadeDone) {
        if (g_astPaused) {
            SDL_Delay(10);
            continue;
        }

        s16 scaledBuf[4096];
        int toPush = 0;
        const int astChannels = (int)g_astHeader.channels;

        SDL_LockMutex(g_astDecodeLock);
        if (g_astDecodePos >= g_astDecodeLen) {
            if (!decodeNextASTBlock()) {
                SDL_UnlockMutex(g_astDecodeLock);
                break;
            }
        }
        int framesRemaining = (int)(g_astDecodeLen - g_astDecodePos) / astChannels;
        int frames = framesRemaining < 2048 ? framesRemaining : 2048;
        for (int j = 0; j < frames; j++) {
            float mixL;
            float mixR;
            astMixFrame(&g_astDecodeBuffer[g_astDecodePos + j * astChannels], astChannels, &mixL, &mixR);
            float out[2] = {mixL, mixR};
            for (int k = 0; k < 2; k++) {
                if (g_astFadeSamplesRemaining > 0) {
                    g_astFadeVolume -= g_astFadeStep;
                    if (g_astFadeVolume < 0.0f) g_astFadeVolume = 0.0f;
                    g_astFadeSamplesRemaining = g_astFadeSamplesRemaining - 1;
                    if (g_astFadeSamplesRemaining == 0) {
                        fadeDone = true;
                    }
                }
                float vol = rainfall::audio::isMuted() ? 0.0f : (PC_AST_MASTER_GAIN * g_astFadeVolume * g_astStreamVolume);
                s32 v = (s32)(out[k] * vol);
                if (v > 32767) v = 32767;
                if (v < -32768) v = -32768;
                scaledBuf[j * 2 + k] = (s16)v;
            }
        }
        toPush = frames * 2;
        g_astDecodePos += frames * astChannels;
        const u32 seekSerial = g_astSeekSerial;
        SDL_UnlockMutex(g_astDecodeLock);

        if (!SDL_PutAudioStreamData(astStream, scaledBuf, toPush * (int)sizeof(s16))) {
            break;
        }

        SDL_LockMutex(g_astDecodeLock);
        if (seekSerial != g_astSeekSerial) {
            SDL_ClearAudioStream(astStream);
        } else {
            g_astFramesSubmitted += (u64)frames;
        }
        SDL_UnlockMutex(g_astDecodeLock);

        int maxQueued = spec.freq * spec.channels * (int)sizeof(s16) / 4;
        while (g_astPlaying && SDL_GetAudioStreamQueued(astStream) > maxQueued) {
            SDL_Delay(10);
        }
    }

    while (g_astPlaying && SDL_GetAudioStreamQueued(astStream) > 0) {
        SDL_Delay(10);
    }

    SDL_LockMutex(g_astDecodeLock);
    g_astOutputStream = nullptr;
    SDL_UnlockMutex(g_astDecodeLock);

    SDL_DestroyAudioStream(astStream);
    g_astPlaying = false;
    return 0;
}
} // namespace rainfall::audio

#endif

namespace rainfall::audio {
} // namespace rainfall::audio

u32 PC_PlayAST(const char* filename, bool loop) {
    PC_StopAST(0);

    rainfall::audio::g_astFile = fopen(filename, "rb");
    if (!rainfall::audio::g_astFile) {
        rainfall::logging::error("audio", "PC_PlayAST: fopen failed for '%s'", filename);
        return 0;
    }

    u8 headerData[0x40];
    if (fread(headerData, 1, 0x40, rainfall::audio::g_astFile) != 0x40) {
        fclose(rainfall::audio::g_astFile);
        rainfall::audio::g_astFile = nullptr;
        return 0;
    }

    rainfall::audio::g_astHeader.magic        = ((u32)headerData[0x00] << 24) | ((u32)headerData[0x01] << 16) | ((u32)headerData[0x02] << 8) | headerData[0x03];
    rainfall::audio::g_astHeader.fileSize     = ((u32)headerData[0x04] << 24) | ((u32)headerData[0x05] << 16) | ((u32)headerData[0x06] << 8) | headerData[0x07];
    rainfall::audio::g_astHeader.format       = headerData[0x09];
    rainfall::audio::g_astHeader.channels     = ((u16)headerData[0x0C] << 8) | headerData[0x0D];
    rainfall::audio::g_astHeader.sampleRate   = ((u32)headerData[0x10] << 24) | ((u32)headerData[0x11] << 16) | ((u32)headerData[0x12] << 8) | headerData[0x13];
    rainfall::audio::g_astHeader.totalSamples = ((u32)headerData[0x14] << 24) | ((u32)headerData[0x15] << 16) | ((u32)headerData[0x16] << 8) | headerData[0x17];
    rainfall::audio::g_astHeader.loopStart    = ((u32)headerData[0x18] << 24) | ((u32)headerData[0x19] << 16) | ((u32)headerData[0x1A] << 8) | headerData[0x1B];
    rainfall::audio::g_astHeader.loopEnd      = ((u32)headerData[0x1C] << 24) | ((u32)headerData[0x1D] << 16) | ((u32)headerData[0x1E] << 8) | headerData[0x1F];
    rainfall::audio::g_astHeader.blockSize    = ((u32)headerData[0x20] << 24) | ((u32)headerData[0x21] << 16) | ((u32)headerData[0x22] << 8) | headerData[0x23];

    if (rainfall::audio::g_astHeader.magic != 0x5354524D) {
        fclose(rainfall::audio::g_astFile);
        rainfall::audio::g_astFile = nullptr;
        return 0;
    }

    rainfall::audio::g_astLooping = loop;
    rainfall::audio::g_astPaused = false;
    rainfall::audio::g_astFadeVolume = 1.0f;
    rainfall::audio::g_astFadeSamplesRemaining = 0;
    rainfall::audio::g_astFadeStep = 0.0f;
    rainfall::audio::g_astStreamVolume = 1.0f;
    for (int c = 0; c < rainfall::audio::PC_AST_MAX_CHANNELS; c++) {
        rainfall::audio::g_astChannelVolume[c] = 1.0f;
    }

    rainfall::audio::g_astBlockSamples = (rainfall::audio::g_astHeader.format == 0) ? (rainfall::audio::g_astHeader.blockSize * 16) / 9
                                                  : rainfall::audio::g_astHeader.blockSize / 2;
    rainfall::audio::g_astLoopStart = rainfall::audio::g_astHeader.loopStart;
    rainfall::audio::g_astLoopEnd = rainfall::audio::g_astHeader.loopEnd;
    if (rainfall::audio::g_astLoopEnd > rainfall::audio::g_astHeader.totalSamples) {
        rainfall::audio::g_astLoopEnd = rainfall::audio::g_astHeader.totalSamples;
    }
    if (rainfall::audio::g_astLoopEnd <= rainfall::audio::g_astLoopStart) {
        rainfall::audio::g_astLoopStart = 0;
        rainfall::audio::g_astLoopEnd = rainfall::audio::g_astHeader.totalSamples;
    }

    SDL_LockMutex(rainfall::audio::g_astDecodeLock);
    snprintf(rainfall::audio::g_astPath, sizeof(rainfall::audio::g_astPath), "%s", filename);
    rainfall::audio::g_astFramesSubmitted = 0;
    rainfall::audio::g_astCurrentBlock = 0;
    rainfall::audio::g_astBlockStartSample = 0;
    rainfall::audio::g_astLoopPending = false;
    rainfall::audio::g_astEndPending = false;
    rainfall::audio::g_astDecodePos = 0;
    rainfall::audio::g_astDecodeLen = 0;
    rainfall::audio::g_astAdpcmL = {0, 0, 0};
    rainfall::audio::g_astAdpcmR = {0, 0, 0};
    rainfall::audio::g_astPlaying = true;
    rainfall::audio::decodeNextASTBlock();
    SDL_UnlockMutex(rainfall::audio::g_astDecodeLock);

#if HAS_SDL3
    rainfall::audio::g_astThread = SDL_CreateThread(rainfall::audio::astPlaybackThreadProc, "ASTThread", nullptr);
    if (!rainfall::audio::g_astThread) {
        rainfall::audio::g_astPlaying = false;
        return 0;
    }
    rainfall::audio::g_astOwner = ++rainfall::audio::g_astTokenCounter;
    return rainfall::audio::g_astOwner;
#else
    g_astPlaying = false;
    return 0;
#endif
}

namespace rainfall::audio {

} // namespace rainfall::audio

void PC_PauseAST(bool paused) {
    if (!rainfall::audio::g_astDecodeLock) {
        rainfall::audio::g_astPaused = paused;
        return;
    }

    SDL_LockMutex(rainfall::audio::g_astDecodeLock);
    rainfall::audio::g_astPaused = paused;
    if (rainfall::audio::g_astOutputStream) {
        if (paused) {
            SDL_PauseAudioStreamDevice(rainfall::audio::g_astOutputStream);
        } else {
            SDL_ResumeAudioStreamDevice(rainfall::audio::g_astOutputStream);
        }
    }
    SDL_UnlockMutex(rainfall::audio::g_astDecodeLock);
}

namespace rainfall::audio {

struct PCMStream {
    s16*  buf;
    int   len;
    int   pos;
    float vol;
    bool  loop;
    int   channels;
    int   sampleRate;
    float gainL;
    float gainR;
    u32   gen;
};

#define PC_PCM_MAX_STREAMS 64
static PCMStream  g_pcmStreams[PC_PCM_MAX_STREAMS];
static SDL_Mutex* g_pcmLock = nullptr;
static u32        g_pcmNextGen = 1;

static inline int pcmSlotOf(int handle) {
    if (handle < 0) return -1;
    int slot = handle & 0xFF;
    if (slot >= PC_PCM_MAX_STREAMS) return -1;
    u32 gen = (u32)handle >> 8;
    if (g_pcmStreams[slot].gen != gen) return -1;
    return slot;
}

static void pcmSetPan(PCMStream& s, float pan) {
    if (pan < 0.0f) pan = 0.0f;
    if (pan > 1.0f) pan = 1.0f;
    float l = sqrtf(2.0f * (1.0f - pan));
    float r = sqrtf(2.0f * pan);
    s.gainL = l > 1.0f ? 1.0f : l;
    s.gainR = r > 1.0f ? 1.0f : r;
}

#define PC_PCM_MAX_SOURCES 8

struct PCMSource {
    PCPCMSourceFn fn;
    void*         user;
    float         vol;
    u32           gen;
};

static PCMSource  g_pcmSources[PC_PCM_MAX_SOURCES];
static SDL_Mutex* g_pcmSourceLock = nullptr;
static u32        g_pcmSourceNextGen = 1;

static inline int pcmSourceSlotOf(int handle) {
    if (handle < 0) return -1;
    int slot = handle & 0xFF;
    if (slot >= PC_PCM_MAX_SOURCES) return -1;
    u32 gen = (u32)handle >> 8;
    if (g_pcmSources[slot].gen != gen) return -1;
    return slot;
}

#define PC_PCM_MIX_MAX_FRAMES 2048

static void pcmSourcesAccumulate(s32* accum, int numStereoFrames) {
    if (!g_pcmSourceLock || numStereoFrames <= 0) return;

    static s16 scratch[PC_PCM_MIX_MAX_FRAMES * 2];

    SDL_LockMutex(g_pcmSourceLock);
    for (int i = 0; i < PC_PCM_MAX_SOURCES; i++) {
        PCMSource& s = g_pcmSources[i];
        if (!s.fn) continue;

        memset(scratch, 0, (size_t)numStereoFrames * 2 * sizeof(s16));
        s.fn(s.user, scratch, numStereoFrames);

        float vol = s.vol;
        for (int f = 0; f < numStereoFrames * 2; f++) {
            accum[f] += (s32)((float)scratch[f] * vol);
        }
    }
    SDL_UnlockMutex(g_pcmSourceLock);
}
} // namespace rainfall::audio


int PC_AddPCMSource(PCPCMSourceFn callback, void* user) {
    if (!callback) return -1;
    if (!rainfall::audio::g_pcmSourceLock) rainfall::audio::g_pcmSourceLock = SDL_CreateMutex();
    SDL_LockMutex(rainfall::audio::g_pcmSourceLock);
    int slot = -1;
    for (int i = 0; i < PC_PCM_MAX_SOURCES; i++) {
        if (!rainfall::audio::g_pcmSources[i].fn) { slot = i; break; }
    }
    if (slot < 0) { SDL_UnlockMutex(rainfall::audio::g_pcmSourceLock); return -1; }
    u32 gen = rainfall::audio::g_pcmSourceNextGen++;
    if (rainfall::audio::g_pcmSourceNextGen > 0x7FFFFFu) rainfall::audio::g_pcmSourceNextGen = 1;
    rainfall::audio::g_pcmSources[slot].fn   = callback;
    rainfall::audio::g_pcmSources[slot].user = user;
    rainfall::audio::g_pcmSources[slot].vol  = 1.0f;
    rainfall::audio::g_pcmSources[slot].gen  = gen;
    SDL_UnlockMutex(rainfall::audio::g_pcmSourceLock);
    return (int)(gen << 8) | slot;
}

void PC_RemovePCMSource(int handle) {
    if (!rainfall::audio::g_pcmSourceLock) return;
    SDL_LockMutex(rainfall::audio::g_pcmSourceLock);
    int slot = rainfall::audio::pcmSourceSlotOf(handle);
    if (slot >= 0) {
        rainfall::audio::g_pcmSources[slot].fn   = nullptr;
        rainfall::audio::g_pcmSources[slot].user = nullptr;
    }
    SDL_UnlockMutex(rainfall::audio::g_pcmSourceLock);
}

void PC_SetPCMSourceVolume(int handle, float volume) {
    if (!rainfall::audio::g_pcmSourceLock) return;
    if (volume < 0.0f) volume = 0.0f;
    if (volume > 1.0f) volume = 1.0f;
    SDL_LockMutex(rainfall::audio::g_pcmSourceLock);
    int slot = rainfall::audio::pcmSourceSlotOf(handle);
    if (slot >= 0) rainfall::audio::g_pcmSources[slot].vol = volume;
    SDL_UnlockMutex(rainfall::audio::g_pcmSourceLock);
}

namespace rainfall::audio {
static void pcmMixInto(s16* output, int numStereoFrames) {
    if (numStereoFrames <= 0) return;
    if (numStereoFrames > PC_PCM_MIX_MAX_FRAMES) numStereoFrames = PC_PCM_MIX_MAX_FRAMES;

    static s32 accum[PC_PCM_MIX_MAX_FRAMES * 2];
    const int total = numStereoFrames * 2;
    for (int i = 0; i < total; i++) accum[i] = output[i];

    pcmSourcesAccumulate(accum, numStereoFrames);

    if (g_pcmLock) {
        SDL_LockMutex(g_pcmLock);
        for (int si = 0; si < PC_PCM_MAX_STREAMS; si++) {
            PCMStream& s = g_pcmStreams[si];
            if (!s.buf) continue;
            for (int fi = 0; fi < numStereoFrames; fi++) {
                if (s.pos >= s.len) {
                    if (s.loop) s.pos = 0;
                    else break;
                }
                if (s.channels == 1) {
                    float v = s.buf[s.pos] * s.vol;
                    accum[fi * 2]     += (s32)(v * s.gainL);
                    accum[fi * 2 + 1] += (s32)(v * s.gainR);
                    s.pos++;
                } else {
                    accum[fi * 2]     += (s32)(s.buf[s.pos]     * s.vol * s.gainL);
                    accum[fi * 2 + 1] += (s32)(s.buf[s.pos + 1] * s.vol * s.gainR);
                    s.pos += 2;
                }
            }
            if (!s.loop && s.pos >= s.len) {
                ::free(s.buf);
                s.buf = nullptr;
            }
        }
        SDL_UnlockMutex(g_pcmLock);
    }

    for (int i = 0; i < total; i++) {
        s32 v = accum[i];
        if (v >  32767) v =  32767;
        if (v < -32768) v = -32768;
        output[i] = (s16)v;
    }
}
} // namespace rainfall::audio


int PC_SubmitPCMPanned(const s16* samples, int numFrames, int channels, float volume, float pan, bool loop) {
    if (!rainfall::audio::g_pcmLock) rainfall::audio::g_pcmLock = SDL_CreateMutex();
    if (!samples || numFrames <= 0 || (channels != 1 && channels != 2)) return -1;
    SDL_LockMutex(rainfall::audio::g_pcmLock);
    int slot = -1;
    for (int i = 0; i < PC_PCM_MAX_STREAMS; i++) {
        if (!rainfall::audio::g_pcmStreams[i].buf) { slot = i; break; }
    }
    if (slot < 0) { SDL_UnlockMutex(rainfall::audio::g_pcmLock); return -1; }
    int total = numFrames * channels;
    s16* buf = (s16*)::malloc((size_t)total * sizeof(s16));
    if (!buf) { SDL_UnlockMutex(rainfall::audio::g_pcmLock); return -1; }
    memcpy(buf, samples, total * sizeof(s16));
    u32 gen = rainfall::audio::g_pcmNextGen++;
    if (rainfall::audio::g_pcmNextGen > 0x7FFFFFu) rainfall::audio::g_pcmNextGen = 1;
    rainfall::audio::PCMStream& s = rainfall::audio::g_pcmStreams[slot];
    s.buf = buf;
    s.len = total;
    s.pos = 0;
    s.vol = volume;
    s.loop = loop;
    s.channels = channels;
    s.sampleRate = PC_AUDIO_SAMPLE_RATE;
    s.gen = gen;
    pcmSetPan(s, pan);
    SDL_UnlockMutex(rainfall::audio::g_pcmLock);
    return (int)(gen << 8) | slot;
}

int PC_SubmitPCM(const s16* samples, int numFrames, int channels, float volume, bool loop) {
    return PC_SubmitPCMPanned(samples, numFrames, channels, volume, 0.5f, loop);
}

void PC_StopPCM(int handle) {
    if (!rainfall::audio::g_pcmLock) return;
    SDL_LockMutex(rainfall::audio::g_pcmLock);
    int slot = rainfall::audio::pcmSlotOf(handle);
    if (slot >= 0 && rainfall::audio::g_pcmStreams[slot].buf) {
        ::free(rainfall::audio::g_pcmStreams[slot].buf);
        rainfall::audio::g_pcmStreams[slot].buf = nullptr;
    }
    SDL_UnlockMutex(rainfall::audio::g_pcmLock);
}

void PC_SetPCMVolume(int handle, float volume) {
    if (!rainfall::audio::g_pcmLock) return;
    SDL_LockMutex(rainfall::audio::g_pcmLock);
    int slot = rainfall::audio::pcmSlotOf(handle);
    if (slot >= 0 && rainfall::audio::g_pcmStreams[slot].buf) rainfall::audio::g_pcmStreams[slot].vol = volume;
    SDL_UnlockMutex(rainfall::audio::g_pcmLock);
}

void PC_SetPCMPan(int handle, float pan) {
    if (!rainfall::audio::g_pcmLock) return;
    SDL_LockMutex(rainfall::audio::g_pcmLock);
    int slot = rainfall::audio::pcmSlotOf(handle);
    if (slot >= 0 && rainfall::audio::g_pcmStreams[slot].buf) pcmSetPan(rainfall::audio::g_pcmStreams[slot], pan);
    SDL_UnlockMutex(rainfall::audio::g_pcmLock);
}

int PC_GetFreePCMStreams() {
    if (!rainfall::audio::g_pcmLock) return PC_PCM_MAX_STREAMS;
    SDL_LockMutex(rainfall::audio::g_pcmLock);
    int free = 0;
    for (int i = 0; i < PC_PCM_MAX_STREAMS; i++) {
        if (!rainfall::audio::g_pcmStreams[i].buf) free++;
    }
    SDL_UnlockMutex(rainfall::audio::g_pcmLock);
    return free;
}

bool PC_IsPCMPlaying(int handle) {
    if (!rainfall::audio::g_pcmLock) return false;
    SDL_LockMutex(rainfall::audio::g_pcmLock);
    int slot = rainfall::audio::pcmSlotOf(handle);
    bool playing = slot >= 0 && rainfall::audio::g_pcmStreams[slot].buf != nullptr;
    SDL_UnlockMutex(rainfall::audio::g_pcmLock);
    return playing;
}

void PC_StopAllPCM() {
    if (!rainfall::audio::g_pcmLock) return;
    SDL_LockMutex(rainfall::audio::g_pcmLock);
    for (int i = 0; i < PC_PCM_MAX_STREAMS; i++) {
        if (rainfall::audio::g_pcmStreams[i].buf) { ::free(rainfall::audio::g_pcmStreams[i].buf); rainfall::audio::g_pcmStreams[i].buf = nullptr; }
    }
    SDL_UnlockMutex(rainfall::audio::g_pcmLock);
}

namespace rainfall::audio {
} // namespace rainfall::audio

void PC_StopAST(u32 token) {
    if (token != 0 && token != rainfall::audio::g_astOwner) return;
    rainfall::audio::g_astPlaying = false;
    rainfall::audio::g_astPaused = false;
    rainfall::audio::g_astFadeSamplesRemaining = 0;
    if (rainfall::audio::g_astThread) {
        SDL_WaitThread(rainfall::audio::g_astThread, nullptr);
        rainfall::audio::g_astThread = nullptr;
    }
    if (rainfall::audio::g_astFile) {
        fclose(rainfall::audio::g_astFile);
        rainfall::audio::g_astFile = nullptr;
    }
    SDL_LockMutex(rainfall::audio::g_astDecodeLock);
    rainfall::audio::g_astDecodePos = 0;
    rainfall::audio::g_astDecodeLen = 0;
    SDL_UnlockMutex(rainfall::audio::g_astDecodeLock);
    rainfall::audio::g_astOwner = 0;
}

namespace rainfall::audio {

} // namespace rainfall::audio

void PC_FadeOutAST(u32 token, u16 directRelease) {
    if (token != 0 && token != rainfall::audio::g_astOwner) return;
    if (!rainfall::audio::g_astPlaying) return;
    int frames = directRelease & 0x3FFF;
    if (frames == 0) {
        PC_StopAST(0);
        return;
    }
    int fadeSamples = frames * ((int)rainfall::audio::g_astHeader.sampleRate / 32);
    if (fadeSamples <= 0) fadeSamples = 1;
    rainfall::audio::g_astFadeVolume = 1.0f;
    rainfall::audio::g_astFadeStep = 1.0f / (float)fadeSamples;
    rainfall::audio::g_astFadeSamplesRemaining = fadeSamples;
}

namespace rainfall::audio {

} // namespace rainfall::audio

void PC_SetASTVolume(u32 token, float volume) {
    if (token != 0 && token != rainfall::audio::g_astOwner) return;
    if (volume < 0.0f) volume = 0.0f;
    if (volume > 1.0f) volume = 1.0f;
    rainfall::audio::g_astStreamVolume = volume;
}

namespace rainfall::audio {

} // namespace rainfall::audio

void PC_SetASTChannelVolume(u32 token, int channel, float volume) {
    if (token != 0 && token != rainfall::audio::g_astOwner) return;
    if (channel < 0 || channel >= rainfall::audio::PC_AST_MAX_CHANNELS) return;
    if (volume < 0.0f) volume = 0.0f;
    if (volume > 1.0f) volume = 1.0f;
    rainfall::audio::g_astChannelVolume[channel] = volume;
}

namespace rainfall::audio {

} // namespace rainfall::audio

bool PC_IsASTPlaying() {
    return rainfall::audio::g_astPlaying;
}

bool PC_GetASTPosition(PCASTPosition* out) {
    if (!out || !rainfall::audio::g_astPlaying || !rainfall::audio::g_astDecodeLock) return false;

    SDL_LockMutex(rainfall::audio::g_astDecodeLock);
    u64 queuedFrames = 0;
    if (rainfall::audio::g_astOutputStream) {
        int queuedBytes = SDL_GetAudioStreamQueued(rainfall::audio::g_astOutputStream);
        if (queuedBytes > 0) queuedFrames = (u64)queuedBytes / (2 * sizeof(s16));
    }
    out->token = rainfall::audio::g_astOwner;
    out->sampleRate = rainfall::audio::g_astHeader.sampleRate;
    out->totalSamples = rainfall::audio::g_astHeader.totalSamples;
    out->playedSamples = rainfall::audio::g_astFramesSubmitted > queuedFrames ? rainfall::audio::g_astFramesSubmitted - queuedFrames : 0;
    snprintf(out->path, sizeof(out->path), "%s", rainfall::audio::g_astPath);
    SDL_UnlockMutex(rainfall::audio::g_astDecodeLock);
    return true;
}

bool PC_SeekAST(u32 token, u64 sample) {
    if (token != 0 && token != rainfall::audio::g_astOwner) return false;
    if (!rainfall::audio::g_astPlaying || !rainfall::audio::g_astDecodeLock) return false;

    SDL_LockMutex(rainfall::audio::g_astDecodeLock);
    const bool sought = rainfall::audio::astSeekToSample(sample);
    SDL_UnlockMutex(rainfall::audio::g_astDecodeLock);
    return sought;
}

void PC_MixAST(s16* output, int numSamples) {
    if (!rainfall::audio::g_astPlaying || !rainfall::audio::g_astFile || rainfall::audio::g_astThread || rainfall::audio::g_astPaused) {
        return;
    }

    SDL_LockMutex(rainfall::audio::g_astDecodeLock);

    float astVolume = rainfall::audio::isMuted() ? 0.0f : rainfall::audio::g_astStreamVolume;
    int astChannels = (int)rainfall::audio::g_astHeader.channels;

    for (int i = 0; i < numSamples; i++) {
        if (rainfall::audio::g_astDecodePos >= rainfall::audio::g_astDecodeLen) {
            if (!rainfall::audio::decodeNextASTBlock()) {
                SDL_UnlockMutex(rainfall::audio::g_astDecodeLock);
                return;
            }
        }

        float frameL;
        float frameR;
        rainfall::audio::astMixFrame(&rainfall::audio::g_astDecodeBuffer[rainfall::audio::g_astDecodePos], astChannels, &frameL, &frameR);

        int outIdx = i * 2;
        s32 mixL = output[outIdx] + (s32)(frameL * astVolume);
        s32 mixR = output[outIdx + 1] + (s32)(frameR * astVolume);

        if (mixL > 32767) mixL = 32767;
        if (mixL < -32768) mixL = -32768;
        if (mixR > 32767) mixR = 32767;
        if (mixR < -32768) mixR = -32768;

        output[outIdx] = (s16)mixL;
        output[outIdx + 1] = (s16)mixR;

        rainfall::audio::g_astDecodePos += astChannels;
        rainfall::audio::g_astFramesSubmitted++;
    }

    SDL_UnlockMutex(rainfall::audio::g_astDecodeLock);
}

namespace rainfall::audio {
} // namespace rainfall::audio


void rainfall::audio::shutdown() {
    stopAudioThread();
    SDL_SetAtomicInt(&g_dmaEnabledAtomic, 0);
    g_dmaEnabled = false;
    g_audioRunning = false;
    g_dmaCallback = nullptr;
    g_dmaStartAddr = 0;
    g_dmaLength = 0;
    if (g_astThread || g_astFile || g_astPlaying) {
        PC_StopAST(0);
    }
    PC_StopAllPCM();
    sdlDeviceClose();
    g_audioInitialized = false;
}


namespace rainfall {
class AudioBackendPC final : public IRFAudioBackend {
public:
    AudioBackendPC() {
        kind = audio::BackendKind::Sdl3;
        name = "sdl3";
    }

    int submitPCM(const s16* samples, int numFrames, int channels, float volume, bool loop) override {
        return PC_SubmitPCM(samples, numFrames, channels, volume, loop);
    }

    int submitPCMPanned(const s16* samples, int numFrames, int channels, float volume, float pan, bool loop) override {
        return PC_SubmitPCMPanned(samples, numFrames, channels, volume, pan, loop);
    }

    void setPCMPan(int handle, float pan) override {
        PC_SetPCMPan(handle, pan);
    }

    int getFreePCMStreams() override {
        return PC_GetFreePCMStreams();
    }

    void stopPCM(int handle) override {
        PC_StopPCM(handle);
    }

    void setPCMVolume(int handle, float volume) override {
        PC_SetPCMVolume(handle, volume);
    }

    bool isPCMPlaying(int handle) override {
        return PC_IsPCMPlaying(handle);
    }

    void stopAllPCM() override {
        PC_StopAllPCM();
    }

    int addPCMSource(PCPCMSourceFn callback, void* user) override {
        return PC_AddPCMSource(callback, user);
    }

    void removePCMSource(int handle) override {
        PC_RemovePCMSource(handle);
    }

    void setPCMSourceVolume(int handle, float volume) override {
        PC_SetPCMSourceVolume(handle, volume);
    }

    int getQueuedAudioFrames() override {
        return PC_GetQueuedAudioFrames();
    }
};
} // namespace rainfall

namespace rainfall::audio {
static rainfall::AudioBackendPC s_audioBackend;
} // namespace rainfall::audio


IRFAudioBackend* rainfall::audio::backendCreateSDL3() {
    return &s_audioBackend;
}
