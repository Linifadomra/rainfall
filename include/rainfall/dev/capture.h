#pragma once

#ifndef RF_DEV_CAPTURE_H
#define RF_DEV_CAPTURE_H

#include "dolphin/types.h"
#include "rainfall/render/gx_internal/state.h"
#include "rainfall/render/gx_internal/shader.h"
#include "rainfall/render/gpu/gpu.h"

#ifdef __cplusplus
extern "C" {
#endif

#if RAINFALL_DEV_MODE

void rfDevCaptureInit(u32 maxDrawsPerCapture);
void rfDevCaptureShutdown(void);

void rfDevCaptureBeginFrame(void);
void rfDevCaptureEndFrame(void);

void rfDevCaptureRecordDraw(const RFGXState* state,
                             const RFShaderConfig* shaderConfig,
                             u64 shaderHash,
                             u8 primitive, u32 vertexOffset, u32 vertCount,
                             const RFGPURenderState* renderState,
                             const RFGPUTexBinding* texBindings, u8 numTexBindings,
                             const RFGPUViewport* viewport);

void rfDevCaptureTrigger(void);
bool rfDevCaptureIsCapturing(void);

#else

static inline void rfDevCaptureInit(u32 m) { (void)m; }
static inline void rfDevCaptureShutdown(void) {}
static inline void rfDevCaptureBeginFrame(void) {}
static inline void rfDevCaptureEndFrame(void) {}
static inline void rfDevCaptureTrigger(void) {}
static inline bool rfDevCaptureIsCapturing(void) { return false; }

#endif

#ifdef __cplusplus
}
#endif

#endif
