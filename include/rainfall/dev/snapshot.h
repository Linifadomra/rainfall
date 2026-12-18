#pragma once

#ifndef RF_DEV_SNAPSHOT_H
#define RF_DEV_SNAPSHOT_H

#include "dolphin/types.h"
#include "rainfall/render/gpu/gpu.h"

#if RAINFALL_DEV_MODE

namespace rainfall::dev {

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
