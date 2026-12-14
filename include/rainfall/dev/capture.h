#pragma once

#ifndef RF_DEV_CAPTURE_H
#define RF_DEV_CAPTURE_H

#include "dolphin/types.h"
#include "rainfall/render/gx_internal/state.h"
#include "rainfall/render/gx_internal/shader.h"
#include "rainfall/render/gpu/gpu.h"

#if RAINFALL_DEV_MODE

namespace rainfall::dev {

void captureInit(u32 maxDrawsPerCapture);
void captureShutdown();

void captureBeginFrame();
void captureEndFrame();

void captureRecordDraw(const rainfall::gx::State* state,
                             const rainfall::shader::Config* shaderConfig,
                             u64 shaderHash,
                             u8 primitive, u32 vertexOffset, u32 vertCount,
                             const rainfall::gpu::RenderState* renderState,
                             const rainfall::gpu::TexBinding* texBindings, u8 numTexBindings,
                             const rainfall::gpu::Viewport* viewport);

void captureTrigger();
bool captureIsCapturing();

} // namespace rainfall::dev

#else

namespace rainfall::dev {

static inline void captureInit(u32 m) { (void)m; }
static inline void captureShutdown() {}
static inline void captureBeginFrame() {}
static inline void captureEndFrame() {}
static inline void captureTrigger() {}
static inline bool captureIsCapturing() { return false; }

} // namespace rainfall::dev

#endif

#endif
