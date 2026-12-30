#pragma once

#ifndef RF_DEV_SNAPSHOT_H
#define RF_DEV_SNAPSHOT_H

#include "dolphin/types.h"
#include "rainfall/render/gpu/gpu.h"

#if RAINFALL_DEV_MODE

#include <map>
#include <string_view>

namespace rainfall::dev {

using CommandCounts = std::map<std::string_view, u32>;

struct FrameReplayResult {
    bool exported = false;
    u64 pixelHash = 0;
    u32 draws = 0;
    u32 copies = 0;
    u32 uniformBytes = 0;
    u32 samples = 0;
    double p10Us = 0;
    double medianUs = 0;
    double p90Us = 0;
    u32 gpuSamples = 0;
    double gpuP10Us = 0;
    double gpuMedianUs = 0;
    double gpuP90Us = 0;
    double sustainedUs = 0;
    CommandCounts commands;
};

void frameReplayRequest(const char* exportPath = nullptr);
const char* frameExportPath();
bool replayFrameFile(const char* path, bool sustained = false);
FrameReplayResult* frameReplayBegin();
const FrameReplayResult& frameReplayResult();

void frameSnapshotRequest();
void frameSnapshotRelease();
bool frameSnapshotPending();
bool frameSnapshotActive();
u32 frameSnapshotDrawCount();
bool frameSnapshotGetDraw(u32 index, gpu::DrawCommand* out);
void frameSnapshotApply(gpu::FrameData* frame);
void frameSnapshotShutdown();

} // namespace rainfall::dev

#else

namespace rainfall::dev {

static inline bool frameSnapshotActive() { return false; }
static inline void frameSnapshotApply(gpu::FrameData*) {}

} // namespace rainfall::dev

#endif

#endif
