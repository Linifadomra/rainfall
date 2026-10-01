#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum RFC3DPresentMode {
    RF_C3D_PRESENT_BLOCKING   = 0,
    RF_C3D_PRESENT_NONBLOCK   = 1,
    RF_C3D_PRESENT_VSYNC      = 2,
    RF_C3D_PRESENT_MODE_COUNT = 3
};

enum RFC3DFrameSkipMode {
    RF_C3D_FRAMESKIP_OFF        = 0,
    RF_C3D_FRAMESKIP_SAFE       = 1,
    RF_C3D_FRAMESKIP_ON         = 2,
    RF_C3D_FRAMESKIP_MODE_COUNT = 3
};

typedef struct RFC3DDiagStats {
    uint64_t beginWaitTicks;
    uint64_t frameEndTicks;
    float    gpuMs;
    float    cpuMs;
    uint32_t presentSkipped;
    uint32_t ringDoubleBuffer;
    uint32_t ringSplit;
    uint32_t ringIndex;
    uint32_t ringCapacity;
    uint32_t ringHighWater;
    uint32_t ringGrowths;
    uint32_t drawCount;
    uint32_t preMergeCount;
    uint32_t vertexBytes;
    uint32_t texTev;
    uint32_t texRequested;
    uint32_t texResolved;
    uint32_t texFallback;
    uint32_t texGraySkipped;
    uint32_t texDirect;
    uint32_t texInvalid;
    uint32_t texCacheMiss;
    uint32_t texLiveCount;
    uint32_t texLiveBytes;
    uint32_t texRetiredCount;
    uint32_t texRetiredBytes;
    uint32_t texCreateFailCount;
    uint32_t texCreateFailBytes;
    uint32_t linearFree;
    uint32_t vramFree;
    uint64_t ovfDrawCommandArrayFull;
    uint64_t ovfVertexRingExhausted;
    uint64_t ovfVertexRingGrowFail;
    uint64_t ovfUniformAllocFail;
    uint64_t ovfTexBindingsAllocFail;
    uint64_t ovfRenderCommandGrowFail;
    uint64_t ovfVertexUploadClamped;
    uint64_t ovfEfbCopyArrayFull;
    uint64_t ovfTextureDecodeOrCreateFail;
    uint64_t ovfGpuTextureCreateFail;
    uint64_t ovfGpuTransferMapFail;
    uint64_t ovfN3dsIndexPackFail;
} RFC3DDiagStats;

void     rfC3DDiagSetEnabled(uint32_t enabled);
void     rfC3DDiagSetPresentMode(uint32_t mode);
uint32_t rfC3DDiagPresentMode(void);
void     rfC3DDiagSetRingDoubleBuffer(uint32_t enabled);
uint32_t rfC3DDiagRingDoubleBuffer(void);
void     rfC3DDiagSetVertexFog(uint32_t enabled);
uint32_t rfC3DDiagVertexFog(void);
void     rfC3DDiagSetTextureEvict(uint32_t enabled);
uint32_t rfC3DDiagTextureEvict(void);
void     rfC3DDiagSetPageReclaim(uint32_t enabled);
uint32_t rfC3DDiagPageReclaim(void);
void     rfC3DDiagSetFrameSkipMode(uint32_t mode);
uint32_t rfC3DDiagFrameSkipMode(void);

#define RF_C3D_EFB_SCALE_MIN     25u
#define RF_C3D_EFB_SCALE_MAX     100u
#define RF_C3D_EFB_SCALE_DEFAULT 100u

typedef struct RFC3DProfileTotals {
    uint64_t frames;
    uint64_t presentSkipped;
    uint64_t prepareTicks;
    uint64_t beginWaitTicks;
    uint64_t emitTicks;
    uint64_t efbTicks;
    uint64_t frameEndTicks;
    uint64_t finishTicks;
    uint64_t gpuMicros;
    uint64_t drawCount;
    uint64_t preMergeCount;
    uint64_t vertexBytes;
    uint64_t commandBytes;
    uint64_t efbCopies;
    uint64_t efbGpuDrains;
    uint64_t efbCpuCaptures;
    uint64_t tevTranslations;
    uint64_t tevApplies;
    uint64_t textureCreates;
    uint64_t textureCreateBytes;
} RFC3DProfileTotals;

void     rfC3DDiagSetEfbScale(uint32_t percent);
uint32_t rfC3DDiagEfbScale(void);
void     rfC3DDiagGetStats(RFC3DDiagStats* out);
void     rfC3DDiagGetProfileTotals(RFC3DProfileTotals* out);

#ifdef __cplusplus
}
#endif
