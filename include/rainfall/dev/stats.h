#pragma once

#ifndef RF_DEV_STATS_H
#define RF_DEV_STATS_H

#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RF_DEV_STATS_HISTORY_SIZE 120

typedef struct RFDevStats {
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
} RFDevStats;

#if RAINFALL_DEV_MODE

void rfDevStatsInit(void);
void rfDevStatsShutdown(void);
void rfDevStatsBeginFrame(void);
void rfDevStatsEndFrame(u32 preMergeDraws, u32 postMergeDraws, u32 vertexBytes,
                         u32 uniformBytes, u32 ringCapacity, u32 uniformCapacity);

void rfDevStatsRecordDraw(void);
void rfDevStatsRecordShaderSwitch(void);
void rfDevStatsRecordTextureSwitch(void);
void rfDevStatsRecordPipelineSwitch(void);
void rfDevStatsRecordShaderCompile(void);
void rfDevStatsRecordTextureCacheHit(void);
void rfDevStatsRecordTextureCacheMiss(void);
void rfDevStatsRecordValidationError(void);
void rfDevStatsRecordValidationWarning(void);

const RFDevStats* rfDevStatsGet(void);

#else

static inline void rfDevStatsInit(void) {}
static inline void rfDevStatsShutdown(void) {}
static inline void rfDevStatsBeginFrame(void) {}
static inline void rfDevStatsEndFrame(u32 a, u32 b, u32 c, u32 d, u32 e, u32 f) {
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f;
}
static inline void rfDevStatsRecordDraw(void) {}
static inline void rfDevStatsRecordShaderSwitch(void) {}
static inline void rfDevStatsRecordTextureSwitch(void) {}
static inline void rfDevStatsRecordPipelineSwitch(void) {}
static inline void rfDevStatsRecordShaderCompile(void) {}

#endif

#ifdef __cplusplus
}
#endif

#endif
