#include "rainfall/dev/stats.h"

#if RAINFALL_DEV_MODE

#include <string.h>

static RFDevStats s_stats = {};
static bool s_initialized = false;

void rfDevStatsInit(void) {
    memset(&s_stats, 0, sizeof(s_stats));
    s_initialized = true;
}

void rfDevStatsShutdown(void) {
    s_initialized = false;
}

void rfDevStatsBeginFrame(void) {
    if (!s_initialized) return;

    s_stats.drawCalls = 0;
    s_stats.shaderSwitches = 0;
    s_stats.textureSwitches = 0;
    s_stats.pipelineSwitches = 0;
    s_stats.vertexBytesUsed = 0;
    s_stats.uniformBytesUsed = 0;
    s_stats.shadersCompiled = 0;
    s_stats.textureCacheHits = 0;
    s_stats.textureCacheMisses = 0;
    s_stats.validationErrors = 0;
    s_stats.validationWarnings = 0;
}

void rfDevStatsEndFrame(u32 preMergeDraws, u32 postMergeDraws, u32 vertexBytes,
                         u32 uniformBytes, u32 ringCapacity, u32 uniformCapacity) {
    if (!s_initialized) return;

    s_stats.gpuCommands = preMergeDraws;
    s_stats.gpuCommandsMerged = preMergeDraws - postMergeDraws;
    s_stats.vertexBytesUsed = vertexBytes;
    s_stats.uniformBytesUsed = uniformBytes;
    s_stats.ringBufferUsagePercent = ringCapacity > 0 ? (f32)vertexBytes / (f32)ringCapacity * 100.0f : 0;
    s_stats.uniformBufferUsagePercent = uniformCapacity > 0 ? (f32)uniformBytes / (f32)uniformCapacity * 100.0f : 0;
    s_stats.frameNumber++;

    u32 hi = s_stats.historyIndex % RF_DEV_STATS_HISTORY_SIZE;
    s_stats.drawCallHistory[hi] = (f32)preMergeDraws;
    s_stats.vertexBytesHistory[hi] = (f32)vertexBytes;
    s_stats.shaderSwitchHistory[hi] = (f32)s_stats.shaderSwitches;
    s_stats.historyIndex++;
}

void rfDevStatsRecordDraw(void)             { s_stats.drawCalls++; }
void rfDevStatsRecordShaderSwitch(void)     { s_stats.shaderSwitches++; }
void rfDevStatsRecordTextureSwitch(void)    { s_stats.textureSwitches++; }
void rfDevStatsRecordPipelineSwitch(void)   { s_stats.pipelineSwitches++; }
void rfDevStatsRecordShaderCompile(void)    { s_stats.shadersCompiled++; }
void rfDevStatsRecordTextureCacheHit(void)  { s_stats.textureCacheHits++; }
void rfDevStatsRecordTextureCacheMiss(void) { s_stats.textureCacheMisses++; }
void rfDevStatsRecordValidationError(void)  { s_stats.validationErrors++; }
void rfDevStatsRecordValidationWarning(void){ s_stats.validationWarnings++; }

const RFDevStats* rfDevStatsGet(void) { return &s_stats; }

#endif
