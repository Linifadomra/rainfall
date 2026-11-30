#include "rainfall/dev/stats.h"

#if RAINFALL_DEV_MODE

#include <cstring>

namespace rainfall::dev {
static rainfall::dev::Stats s_stats = {};
static bool s_initialized = false;
} // namespace rainfall::dev


void rainfall::dev::statsInit() {
    memset(&s_stats, 0, sizeof(s_stats));
    s_initialized = true;
}

void rainfall::dev::statsShutdown() {
    s_initialized = false;
}

void rainfall::dev::statsBeginFrame() {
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

void rainfall::dev::statsEndFrame(u32 preMergeDraws, u32 postMergeDraws, u32 vertexBytes,
                                  u32 uniformBytes, u32 ringCapacity, u32 uniformCapacity) {
    if (!s_initialized) return;

    s_stats.gpuCommands = preMergeDraws;
    s_stats.gpuCommandsMerged = preMergeDraws - postMergeDraws;
    s_stats.vertexBytesUsed = vertexBytes;
    s_stats.uniformBytesUsed = uniformBytes;
    s_stats.ringBufferUsagePercent = ringCapacity > 0 ? (f32)vertexBytes / (f32)ringCapacity * 100.0f : 0;
    s_stats.uniformBufferUsagePercent = uniformCapacity > 0 ? (f32)uniformBytes / (f32)uniformCapacity * 100.0f : 0;
    s_stats.frameNumber++;

    u32 hi = s_stats.historyIndex % rainfall::dev::kStatsHistorySize;
    s_stats.drawCallHistory[hi] = (f32)preMergeDraws;
    s_stats.vertexBytesHistory[hi] = (f32)vertexBytes;
    s_stats.shaderSwitchHistory[hi] = (f32)s_stats.shaderSwitches;
    s_stats.historyIndex++;
}

void rainfall::dev::statsRecordDraw()             { s_stats.drawCalls++; }
void rainfall::dev::statsRecordShaderSwitch()     { s_stats.shaderSwitches++; }
void rainfall::dev::statsRecordTextureSwitch()    { s_stats.textureSwitches++; }
void rainfall::dev::statsRecordPipelineSwitch()   { s_stats.pipelineSwitches++; }
void rainfall::dev::statsRecordShaderCompile()    { s_stats.shadersCompiled++; }
void rainfall::dev::statsRecordTextureCacheHit()  { s_stats.textureCacheHits++; }
void rainfall::dev::statsRecordTextureCacheMiss() { s_stats.textureCacheMisses++; }
void rainfall::dev::statsRecordValidationError()  { s_stats.validationErrors++; }
void rainfall::dev::statsRecordValidationWarning(){ s_stats.validationWarnings++; }

const rainfall::dev::Stats* rainfall::dev::statsGet() { return &s_stats; }

#endif
