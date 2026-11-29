#pragma once

#ifndef RF_DEV_STATS_H
#define RF_DEV_STATS_H

#include "dolphin/types.h"

#define RF_DEV_STATS_HISTORY_SIZE 120

namespace rainfall::dev {
struct Stats {
    u32 drawCalls;
    u32 gpuCommands;
    u32 gpuCommandsMerged;
    u32 shaderSwitches;
    u32 textureSwitches;
    u32 pipelineSwitches;
    u32 vertexBytesUsed;
    u32 uniformBytesUsed;

    u32 textureCacheHits;
    u32 textureCacheMisses;
    u32 textureCacheSize;
    u32 textureCacheBytes;

    u32 pipelineCacheHits;
    u32 pipelineCacheMisses;
    u32 pipelineCacheSize;
    u32 shadersCompiled;

    f32 ringBufferUsagePercent;
    f32 uniformBufferUsagePercent;

    u32 validationErrors;
    u32 validationWarnings;

    u32 frameNumber;

    u32 historyIndex;
    f32 drawCallHistory[RF_DEV_STATS_HISTORY_SIZE];
    f32 vertexBytesHistory[RF_DEV_STATS_HISTORY_SIZE];
    f32 shaderSwitchHistory[RF_DEV_STATS_HISTORY_SIZE];
};
} // namespace rainfall::dev

#if RAINFALL_DEV_MODE

namespace rainfall::dev {

void statsInit(void);
void statsShutdown(void);
void statsBeginFrame(void);
void statsEndFrame(u32 preMergeDraws, u32 postMergeDraws, u32 vertexBytes,
                         u32 uniformBytes, u32 ringCapacity, u32 uniformCapacity);

void statsRecordDraw(void);
void statsRecordShaderSwitch(void);
void statsRecordTextureSwitch(void);
void statsRecordPipelineSwitch(void);
void statsRecordShaderCompile(void);
void statsRecordTextureCacheHit(void);
void statsRecordTextureCacheMiss(void);
void statsRecordValidationError(void);
void statsRecordValidationWarning(void);

const rainfall::dev::Stats* statsGet(void);

} // namespace rainfall::dev

#else

namespace rainfall::dev {

static inline void statsInit(void) {}
static inline void statsShutdown(void) {}
static inline void statsBeginFrame(void) {}
static inline void statsEndFrame(u32 a, u32 b, u32 c, u32 d, u32 e, u32 f) {
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f;
}
static inline void statsRecordDraw(void) {}
static inline void statsRecordShaderSwitch(void) {}
static inline void statsRecordTextureSwitch(void) {}
static inline void statsRecordPipelineSwitch(void) {}
static inline void statsRecordShaderCompile(void) {}

} // namespace rainfall::dev

#endif

#endif
