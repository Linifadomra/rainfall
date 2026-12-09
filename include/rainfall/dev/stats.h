#pragma once

#ifndef RF_DEV_STATS_H
#define RF_DEV_STATS_H

#include "dolphin/types.h"

namespace rainfall::dev {
inline constexpr int kStatsHistorySize = 120;
} // namespace rainfall::dev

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
    f32 drawCallHistory[kStatsHistorySize];
    f32 vertexBytesHistory[kStatsHistorySize];
    f32 shaderSwitchHistory[kStatsHistorySize];
};
} // namespace rainfall::dev

#if RAINFALL_DEV_MODE

namespace rainfall::dev {

void statsInit();
void statsShutdown();
void statsBeginFrame();
void statsEndFrame(u32 preMergeDraws, u32 postMergeDraws, u32 vertexBytes,
                         u32 uniformBytes, u32 ringCapacity, u32 uniformCapacity);

void statsRecordDraw();
void statsRecordShaderSwitch();
void statsRecordTextureSwitch();
void statsRecordPipelineSwitch();
void statsRecordShaderCompile();
void statsRecordTextureCacheHit();
void statsRecordTextureCacheMiss();
void statsRecordValidationError();
void statsRecordValidationWarning();

const rainfall::dev::Stats* statsGet();

} // namespace rainfall::dev

#else

namespace rainfall::dev {

static inline void statsInit() {}
static inline void statsShutdown() {}
static inline void statsBeginFrame() {}
static inline void statsEndFrame(u32 a, u32 b, u32 c, u32 d, u32 e, u32 f) {
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f;
}
static inline void statsRecordDraw() {}
static inline void statsRecordShaderSwitch() {}
static inline void statsRecordTextureSwitch() {}
static inline void statsRecordPipelineSwitch() {}
static inline void statsRecordShaderCompile() {}

} // namespace rainfall::dev

#endif

#endif
