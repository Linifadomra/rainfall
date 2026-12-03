#include "rainfall/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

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
#include <time.h>
#endif

#include "dolphin/types.h"
#include "dolphin/ai.h"
#include "dolphin/dsp.h"
#include "dolphin/ar.h"

#include "rainfall/platform/pc.h"
#include "rainfall/audio/audio.h"
#include "audio_engine_pc.h"
#include "rainfall/audio/audio_sdl_device.h"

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

extern "C" u32 pcGetCurrentFrame();
static bool g_audioInitialized = false;
static bool g_audioRunning = false;
static AIDCallback g_dmaCallback = NULL;
static u32 g_dspSampleRate = AI_SAMPLERATE_48KHZ;

static uintptr_t g_dmaStartAddr = 0;
static u32 g_dmaLength = 0;
static bool g_dmaEnabled = false;

void PC_MixAST(s16* output, int numSamples);
static void pcm_mix_into(s16* output, int numStereoFrames);

#if HAS_SDL3
static SDL_Mutex* g_astDecodeLock = nullptr;
static SDL_Thread* g_astThread = nullptr;
static SDL_AudioStream* g_astOutputStream = nullptr;
static SDL_AtomicInt g_dmaEnabledAtomic;
static SDL_Mutex* g_audioPumpMutex = nullptr;
static SDL_Condition* g_audioPumpCond = nullptr;
#endif

static bool g_pcAudioMuted = false;

static volatile bool g_inDMACallback = false;

static SDL_Thread* g_audioThread = nullptr;
static volatile bool g_audioThreadRunning = false;

static void audioShutdownAtExit(void) {
    g_audioThreadRunning = false;
    if (g_audioThread) {
        if (SDL_GetThreadID(g_audioThread) != SDL_GetCurrentThreadID()) {
            SDL_WaitThread(g_audioThread, NULL);
        }
        g_audioThread = nullptr;
    }
    rfAudioSDLDeviceClose();
}

static std::mutex g_audioMixerMutex;

extern "C" void rfAudioMixerLock(void) {
    g_audioMixerMutex.lock();
}

extern "C" void rfAudioMixerUnlock(void) {
    g_audioMixerMutex.unlock();
}

static bool initSDLAudio() {
    static bool registeredAtExit = false;
    if (!registeredAtExit) {
        atexit(audioShutdownAtExit);
        registeredAtExit = true;
    }
    return rfAudioSDLDeviceOpen(PC_AUDIO_SAMPLE_RATE, PC_AUDIO_CHANNELS);
}

static void pushAudioToSDL(s16* data, int numStereoFrames) {
    static const s16 silence[PC_AUDIO_PREROLL_FRAMES * PC_AUDIO_CHANNELS] = {};
    int queued = rfAudioSDLDeviceGetQueuedFrames();
    if (queued < PC_AUDIO_MIN_QUEUE_FRAMES) {
        rfAudioSDLDevicePush(silence, PC_AUDIO_PREROLL_FRAMES - queued);
    }
    if (g_pcAudioMuted) {
        memset(data, 0, numStereoFrames * PC_AUDIO_CHANNELS * sizeof(s16));
    }
    rfAudioSDLDevicePush(data, numStereoFrames);
}

int PC_GetQueuedAudioFrames(void) {
    return rfAudioSDLDeviceGetQueuedFrames();
}

static int SDLCALL audioThreadProc(void* param) {
    (void)param;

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

    while (g_audioThreadRunning && SDL_WasInit(SDL_INIT_AUDIO)) {
        Uint64 now = SDL_GetPerformanceCounter();

        int pumps = 0;
        while (now >= nextPump && pumps < 4) {
            nextPump += dmaIntervalTicks;
            pumps++;

            if (SDL_GetAtomicInt(&g_dmaEnabledAtomic) && g_dmaCallback) {
                g_inDMACallback = true;
                {
                    std::lock_guard<std::mutex> mixerLock(g_audioMixerMutex);
                    g_dmaCallback();
                }
                g_inDMACallback = false;
                if (SDL_GetAtomicInt(&g_dmaEnabledAtomic) && g_dmaStartAddr && g_dmaLength) {
                    s16* dmaData = (s16*)g_dmaStartAddr;
                    u32 numStereoFrames = g_dmaLength / (sizeof(s16) * 2);
                    if (numStereoFrames > 0 && numStereoFrames <= 1024) {
                        s16 outBuf[2048];
                        for (u32 i = 0; i < numStereoFrames; i++) {
                            outBuf[i * 2]     = dmaData[i * 2];
                            outBuf[i * 2 + 1] = dmaData[i * 2 + 1];
                        }
                        PC_MixAST(outBuf, (int)numStereoFrames);
                        pcm_mix_into(outBuf, (int)numStereoFrames);
                        pushAudioToSDL(outBuf, (int)numStereoFrames);
                    }
                }
            } else if (!g_astThread) {
                memset(astBuf, 0, sizeof(astBuf));
                PC_MixAST(astBuf, PC_DMA_FRAME_SAMPLES);
                pcm_mix_into(astBuf, PC_DMA_FRAME_SAMPLES);
                pushAudioToSDL(astBuf, PC_DMA_FRAME_SAMPLES);
            }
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
            clock_nanosleep(CLOCK_MONOTONIC, 0, &ts, NULL);
        }
#endif
    }

#ifdef _WIN32
    timeEndPeriod(1);
#endif
    return 0;
}

void PC_GetAudioStatus(bool* initialized, bool* running, int* activeVoices) {
    *initialized = g_audioInitialized;
    *running = g_audioRunning;
    *activeVoices = 0;
}


bool rfAudioEngineInit() {
#if HAS_SDL3
    if (!g_astDecodeLock) {
        g_astDecodeLock = SDL_CreateMutex();
    }
    if (!g_audioPumpMutex) {
        g_audioPumpMutex = SDL_CreateMutex();
    }
    if (!g_audioPumpCond) {
        g_audioPumpCond = SDL_CreateCondition();
    }
    if (!rfAudioSDLDeviceIsOpen()) {
        if (!initSDLAudio()) {
            return false;
        }
    }
#endif

    g_audioInitialized = true;
    return true;
}

void rfAudioEngineReset() {
    if (g_audioThread) {
        g_audioThreadRunning = false;
        if (SDL_GetThreadID(g_audioThread) != SDL_GetCurrentThreadID()) {
            SDL_WaitThread(g_audioThread, NULL);
            g_audioThread = nullptr;
        }
    }
    rfAudioSDLDeviceClear();
    g_audioInitialized = false;
    g_audioRunning = false;
}

bool rfAudioEngineIsInitialized() {
    return g_audioInitialized;
}

bool rfAudioEngineIsRunning() {
    return g_audioRunning;
}

void rfAudioEngineStartDMA() {
    SDL_SetAtomicInt(&g_dmaEnabledAtomic, 1);
    g_dmaEnabled = true;
    g_audioRunning = true;
    if (!g_audioThread) {
        g_audioThreadRunning = true;
        g_audioThread = SDL_CreateThread(audioThreadProc, "AudioThread", NULL);
    }
}

void rfAudioEngineStopDMA() {
    SDL_SetAtomicInt(&g_dmaEnabledAtomic, 0);
    g_dmaEnabled = false;
    g_audioRunning = false;
    if (g_audioThread) {
        g_audioThreadRunning = false;
        SDL_WaitThread(g_audioThread, NULL);
        g_audioThread = nullptr;
    }
    rfAudioSDLDeviceClear();
}

bool rfAudioEngineDMAEnabled() {
    return g_dmaEnabled;
}

void rfAudioEngineSetDMATarget(uintptr_t startAddr, u32 length) {
    g_dmaStartAddr = startAddr;
    g_dmaLength = length;
}

uintptr_t rfAudioEngineGetDMAStartAddr() {
    return g_dmaStartAddr;
}

u32 rfAudioEngineGetDMALength() {
    return g_dmaLength;
}

AIDCallback rfAudioEngineSetDMACallback(AIDCallback callback) {
    AIDCallback old = g_dmaCallback;
    g_dmaCallback = callback;
    return old;
}

void rfAudioEngineSetSampleRate(u32 rate) {
    g_dspSampleRate = rate;
}

u32 rfAudioEngineGetSampleRate() {
    return g_dspSampleRate;
}

// TODO: currently called via extern "C" in host.
extern "C" int pcAudioGetMuted(void) {
    return g_pcAudioMuted ? 1 : 0;
}

extern "C" void pcAudioSetMuted(int muted) {
    g_pcAudioMuted = (muted != 0);
    rfAudioSDLDeviceSetMuted(g_pcAudioMuted);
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

void PC_StopAST(u32 token);

#if HAS_SDL3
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
        SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (!astStream) {
        RF_ERROR("audio", "AST stream open failed: %s", SDL_GetError());
        g_astPlaying = false;
        return 1;
    }
    SDL_ResumeAudioStreamDevice(astStream);

    SDL_LockMutex(g_astDecodeLock);
    g_astOutputStream = astStream;
    SDL_UnlockMutex(g_astDecodeLock);

    bool wasPaused = false;
    bool fadeDone = false;
    while (g_astPlaying && !fadeDone) {
        if (g_astPaused) {
            if (!wasPaused) {
                SDL_ClearAudioStream(astStream);
                wasPaused = true;
            }
            SDL_Delay(10);
            continue;
        }
        wasPaused = false;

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
                float vol = g_pcAudioMuted ? 0.0f : (PC_AST_MASTER_GAIN * g_astFadeVolume * g_astStreamVolume);
                s32 v = (s32)(out[k] * vol);
                if (v > 32767) v = 32767;
                if (v < -32768) v = -32768;
                scaledBuf[j * 2 + k] = (s16)v;
            }
        }
        toPush = frames * 2;
        g_astDecodePos += frames * astChannels;
        SDL_UnlockMutex(g_astDecodeLock);

        if (!SDL_PutAudioStreamData(astStream, scaledBuf, toPush * (int)sizeof(s16))) {
            break;
        }

        SDL_LockMutex(g_astDecodeLock);
        g_astFramesSubmitted += (u64)frames;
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
#endif

u32 PC_PlayAST(const char* filename, bool loop) {
    PC_StopAST(0);

    g_astFile = fopen(filename, "rb");
    if (!g_astFile) {
        RF_ERROR("audio", "PC_PlayAST: fopen failed for '%s'", filename);
        return 0;
    }

    u8 headerData[0x40];
    if (fread(headerData, 1, 0x40, g_astFile) != 0x40) {
        fclose(g_astFile);
        g_astFile = nullptr;
        return 0;
    }

    g_astHeader.magic        = ((u32)headerData[0x00] << 24) | ((u32)headerData[0x01] << 16) | ((u32)headerData[0x02] << 8) | headerData[0x03];
    g_astHeader.fileSize     = ((u32)headerData[0x04] << 24) | ((u32)headerData[0x05] << 16) | ((u32)headerData[0x06] << 8) | headerData[0x07];
    g_astHeader.format       = headerData[0x09];
    g_astHeader.channels     = ((u16)headerData[0x0C] << 8) | headerData[0x0D];
    g_astHeader.sampleRate   = ((u32)headerData[0x10] << 24) | ((u32)headerData[0x11] << 16) | ((u32)headerData[0x12] << 8) | headerData[0x13];
    g_astHeader.totalSamples = ((u32)headerData[0x14] << 24) | ((u32)headerData[0x15] << 16) | ((u32)headerData[0x16] << 8) | headerData[0x17];
    g_astHeader.loopStart    = ((u32)headerData[0x18] << 24) | ((u32)headerData[0x19] << 16) | ((u32)headerData[0x1A] << 8) | headerData[0x1B];
    g_astHeader.loopEnd      = ((u32)headerData[0x1C] << 24) | ((u32)headerData[0x1D] << 16) | ((u32)headerData[0x1E] << 8) | headerData[0x1F];
    g_astHeader.blockSize    = ((u32)headerData[0x20] << 24) | ((u32)headerData[0x21] << 16) | ((u32)headerData[0x22] << 8) | headerData[0x23];

    if (g_astHeader.magic != 0x5354524D) {
        fclose(g_astFile);
        g_astFile = nullptr;
        return 0;
    }

    g_astLooping = loop;
    g_astPaused = false;
    g_astFadeVolume = 1.0f;
    g_astFadeSamplesRemaining = 0;
    g_astFadeStep = 0.0f;
    g_astStreamVolume = 1.0f;
    for (int c = 0; c < PC_AST_MAX_CHANNELS; c++) {
        g_astChannelVolume[c] = 1.0f;
    }

    g_astBlockSamples = (g_astHeader.format == 0) ? (g_astHeader.blockSize * 16) / 9
                                                  : g_astHeader.blockSize / 2;
    g_astLoopStart = g_astHeader.loopStart;
    g_astLoopEnd = g_astHeader.loopEnd;
    if (g_astLoopEnd > g_astHeader.totalSamples) {
        g_astLoopEnd = g_astHeader.totalSamples;
    }
    if (g_astLoopEnd <= g_astLoopStart) {
        g_astLoopStart = 0;
        g_astLoopEnd = g_astHeader.totalSamples;
    }

    SDL_LockMutex(g_astDecodeLock);
    snprintf(g_astPath, sizeof(g_astPath), "%s", filename);
    g_astFramesSubmitted = 0;
    g_astCurrentBlock = 0;
    g_astBlockStartSample = 0;
    g_astLoopPending = false;
    g_astEndPending = false;
    g_astDecodePos = 0;
    g_astDecodeLen = 0;
    g_astAdpcmL = {0, 0, 0};
    g_astAdpcmR = {0, 0, 0};
    g_astPlaying = true;
    decodeNextASTBlock();
    SDL_UnlockMutex(g_astDecodeLock);

#if HAS_SDL3
    g_astThread = SDL_CreateThread(astPlaybackThreadProc, "ASTThread", NULL);
    if (!g_astThread) {
        g_astPlaying = false;
        return 0;
    }
    g_astOwner = ++g_astTokenCounter;
    return g_astOwner;
#else
    g_astPlaying = false;
    return 0;
#endif
}

void PC_PauseAST(bool paused) {
    g_astPaused = paused;
}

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

static inline int pcm_slot_of(int handle) {
    if (handle < 0) return -1;
    int slot = handle & 0xFF;
    if (slot >= PC_PCM_MAX_STREAMS) return -1;
    u32 gen = (u32)handle >> 8;
    if (g_pcmStreams[slot].gen != gen) return -1;
    return slot;
}

static void pcm_set_pan(PCMStream& s, float pan) {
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

static inline int pcm_source_slot_of(int handle) {
    if (handle < 0) return -1;
    int slot = handle & 0xFF;
    if (slot >= PC_PCM_MAX_SOURCES) return -1;
    u32 gen = (u32)handle >> 8;
    if (g_pcmSources[slot].gen != gen) return -1;
    return slot;
}

#define PC_PCM_MIX_MAX_FRAMES 2048

static void pcm_sources_accumulate(s32* accum, int numStereoFrames) {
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

int PC_AddPCMSource(PCPCMSourceFn callback, void* user) {
    if (!callback) return -1;
    if (!g_pcmSourceLock) g_pcmSourceLock = SDL_CreateMutex();
    SDL_LockMutex(g_pcmSourceLock);
    int slot = -1;
    for (int i = 0; i < PC_PCM_MAX_SOURCES; i++) {
        if (!g_pcmSources[i].fn) { slot = i; break; }
    }
    if (slot < 0) { SDL_UnlockMutex(g_pcmSourceLock); return -1; }
    u32 gen = g_pcmSourceNextGen++;
    if (g_pcmSourceNextGen > 0x7FFFFFu) g_pcmSourceNextGen = 1;
    g_pcmSources[slot].fn   = callback;
    g_pcmSources[slot].user = user;
    g_pcmSources[slot].vol  = 1.0f;
    g_pcmSources[slot].gen  = gen;
    SDL_UnlockMutex(g_pcmSourceLock);
    return (int)(gen << 8) | slot;
}

void PC_RemovePCMSource(int handle) {
    if (!g_pcmSourceLock) return;
    SDL_LockMutex(g_pcmSourceLock);
    int slot = pcm_source_slot_of(handle);
    if (slot >= 0) {
        g_pcmSources[slot].fn   = nullptr;
        g_pcmSources[slot].user = nullptr;
    }
    SDL_UnlockMutex(g_pcmSourceLock);
}

void PC_SetPCMSourceVolume(int handle, float volume) {
    if (!g_pcmSourceLock) return;
    if (volume < 0.0f) volume = 0.0f;
    if (volume > 1.0f) volume = 1.0f;
    SDL_LockMutex(g_pcmSourceLock);
    int slot = pcm_source_slot_of(handle);
    if (slot >= 0) g_pcmSources[slot].vol = volume;
    SDL_UnlockMutex(g_pcmSourceLock);
}

static void pcm_mix_into(s16* output, int numStereoFrames) {
    if (numStereoFrames <= 0) return;
    if (numStereoFrames > PC_PCM_MIX_MAX_FRAMES) numStereoFrames = PC_PCM_MIX_MAX_FRAMES;

    static s32 accum[PC_PCM_MIX_MAX_FRAMES * 2];
    const int total = numStereoFrames * 2;
    for (int i = 0; i < total; i++) accum[i] = output[i];

    pcm_sources_accumulate(accum, numStereoFrames);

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

int PC_SubmitPCMPanned(const s16* samples, int numFrames, int channels, float volume, float pan, bool loop) {
    if (!g_pcmLock) g_pcmLock = SDL_CreateMutex();
    if (!samples || numFrames <= 0 || (channels != 1 && channels != 2)) return -1;
    SDL_LockMutex(g_pcmLock);
    int slot = -1;
    for (int i = 0; i < PC_PCM_MAX_STREAMS; i++) {
        if (!g_pcmStreams[i].buf) { slot = i; break; }
    }
    if (slot < 0) { SDL_UnlockMutex(g_pcmLock); return -1; }
    int total = numFrames * channels;
    s16* buf = (s16*)::malloc((size_t)total * sizeof(s16));
    if (!buf) { SDL_UnlockMutex(g_pcmLock); return -1; }
    memcpy(buf, samples, total * sizeof(s16));
    u32 gen = g_pcmNextGen++;
    if (g_pcmNextGen > 0x7FFFFFu) g_pcmNextGen = 1;
    PCMStream& s = g_pcmStreams[slot];
    s.buf = buf;
    s.len = total;
    s.pos = 0;
    s.vol = volume;
    s.loop = loop;
    s.channels = channels;
    s.sampleRate = PC_AUDIO_SAMPLE_RATE;
    s.gen = gen;
    pcm_set_pan(s, pan);
    SDL_UnlockMutex(g_pcmLock);
    return (int)(gen << 8) | slot;
}

int PC_SubmitPCM(const s16* samples, int numFrames, int channels, float volume, bool loop) {
    return PC_SubmitPCMPanned(samples, numFrames, channels, volume, 0.5f, loop);
}

void PC_StopPCM(int handle) {
    if (!g_pcmLock) return;
    SDL_LockMutex(g_pcmLock);
    int slot = pcm_slot_of(handle);
    if (slot >= 0 && g_pcmStreams[slot].buf) {
        ::free(g_pcmStreams[slot].buf);
        g_pcmStreams[slot].buf = nullptr;
    }
    SDL_UnlockMutex(g_pcmLock);
}

void PC_SetPCMVolume(int handle, float volume) {
    if (!g_pcmLock) return;
    SDL_LockMutex(g_pcmLock);
    int slot = pcm_slot_of(handle);
    if (slot >= 0 && g_pcmStreams[slot].buf) g_pcmStreams[slot].vol = volume;
    SDL_UnlockMutex(g_pcmLock);
}

void PC_SetPCMPan(int handle, float pan) {
    if (!g_pcmLock) return;
    SDL_LockMutex(g_pcmLock);
    int slot = pcm_slot_of(handle);
    if (slot >= 0 && g_pcmStreams[slot].buf) pcm_set_pan(g_pcmStreams[slot], pan);
    SDL_UnlockMutex(g_pcmLock);
}

int PC_GetFreePCMStreams(void) {
    if (!g_pcmLock) return PC_PCM_MAX_STREAMS;
    SDL_LockMutex(g_pcmLock);
    int free = 0;
    for (int i = 0; i < PC_PCM_MAX_STREAMS; i++) {
        if (!g_pcmStreams[i].buf) free++;
    }
    SDL_UnlockMutex(g_pcmLock);
    return free;
}

bool PC_IsPCMPlaying(int handle) {
    if (!g_pcmLock) return false;
    SDL_LockMutex(g_pcmLock);
    int slot = pcm_slot_of(handle);
    bool playing = slot >= 0 && g_pcmStreams[slot].buf != nullptr;
    SDL_UnlockMutex(g_pcmLock);
    return playing;
}

void PC_StopAllPCM() {
    if (!g_pcmLock) return;
    SDL_LockMutex(g_pcmLock);
    for (int i = 0; i < PC_PCM_MAX_STREAMS; i++) {
        if (g_pcmStreams[i].buf) { ::free(g_pcmStreams[i].buf); g_pcmStreams[i].buf = nullptr; }
    }
    SDL_UnlockMutex(g_pcmLock);
}

void PC_StopAST(u32 token) {
    if (token != 0 && token != g_astOwner) return;
    g_astPlaying = false;
    g_astPaused = false;
    g_astFadeSamplesRemaining = 0;
    if (g_astThread) {
        SDL_WaitThread(g_astThread, NULL);
        g_astThread = nullptr;
    }
    if (g_astFile) {
        fclose(g_astFile);
        g_astFile = nullptr;
    }
    SDL_LockMutex(g_astDecodeLock);
    g_astDecodePos = 0;
    g_astDecodeLen = 0;
    SDL_UnlockMutex(g_astDecodeLock);
    g_astOwner = 0;
}

void PC_FadeOutAST(u32 token, u16 directRelease) {
    if (token != 0 && token != g_astOwner) return;
    if (!g_astPlaying) return;
    int frames = directRelease & 0x3FFF;
    if (frames == 0) {
        PC_StopAST(0);
        return;
    }
    int fadeSamples = frames * ((int)g_astHeader.sampleRate / 32);
    if (fadeSamples <= 0) fadeSamples = 1;
    g_astFadeVolume = 1.0f;
    g_astFadeStep = 1.0f / (float)fadeSamples;
    g_astFadeSamplesRemaining = fadeSamples;
}

void PC_SetASTVolume(u32 token, float volume) {
    if (token != 0 && token != g_astOwner) return;
    if (volume < 0.0f) volume = 0.0f;
    if (volume > 1.0f) volume = 1.0f;
    g_astStreamVolume = volume;
}

void PC_SetASTChannelVolume(u32 token, int channel, float volume) {
    if (token != 0 && token != g_astOwner) return;
    if (channel < 0 || channel >= PC_AST_MAX_CHANNELS) return;
    if (volume < 0.0f) volume = 0.0f;
    if (volume > 1.0f) volume = 1.0f;
    g_astChannelVolume[channel] = volume;
}

bool PC_IsASTPlaying() {
    return g_astPlaying;
}

bool PC_GetASTPosition(PCASTPosition* out) {
    if (!out || !g_astPlaying || !g_astDecodeLock) return false;

    SDL_LockMutex(g_astDecodeLock);
    u64 queuedFrames = 0;
    if (g_astOutputStream) {
        int queuedBytes = SDL_GetAudioStreamQueued(g_astOutputStream);
        if (queuedBytes > 0) queuedFrames = (u64)queuedBytes / (2 * sizeof(s16));
    }
    out->token = g_astOwner;
    out->sampleRate = g_astHeader.sampleRate;
    out->playedSamples = g_astFramesSubmitted > queuedFrames ? g_astFramesSubmitted - queuedFrames : 0;
    snprintf(out->path, sizeof(out->path), "%s", g_astPath);
    SDL_UnlockMutex(g_astDecodeLock);
    return true;
}

void PC_MixAST(s16* output, int numSamples) {
    if (!g_astPlaying || !g_astFile || g_astThread || g_astPaused) {
        return;
    }

    SDL_LockMutex(g_astDecodeLock);

    float astVolume = g_pcAudioMuted ? 0.0f : g_astStreamVolume;
    int astChannels = (int)g_astHeader.channels;

    for (int i = 0; i < numSamples; i++) {
        if (g_astDecodePos >= g_astDecodeLen) {
            if (!decodeNextASTBlock()) {
                SDL_UnlockMutex(g_astDecodeLock);
                return;
            }
        }

        float frameL;
        float frameR;
        astMixFrame(&g_astDecodeBuffer[g_astDecodePos], astChannels, &frameL, &frameR);

        int outIdx = i * 2;
        s32 mixL = output[outIdx] + (s32)(frameL * astVolume);
        s32 mixR = output[outIdx + 1] + (s32)(frameR * astVolume);

        if (mixL > 32767) mixL = 32767;
        if (mixL < -32768) mixL = -32768;
        if (mixR > 32767) mixR = 32767;
        if (mixR < -32768) mixR = -32768;

        output[outIdx] = (s16)mixL;
        output[outIdx + 1] = (s16)mixR;

        g_astDecodePos += astChannels;
        g_astFramesSubmitted++;
    }

    SDL_UnlockMutex(g_astDecodeLock);
}

class RFAudioBackendPC final : public IRFAudioBackend {
public:
    RFAudioBackendPC() {
        kind = RF_AUDIO_BACKEND_KIND_SDL3;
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

static RFAudioBackendPC s_audioBackend;

IRFAudioBackend* rfAudioBackendCreate_SDL3() {
    return &s_audioBackend;
}
