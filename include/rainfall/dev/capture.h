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

void rf_dev_capture_init(u32 maxDrawsPerCapture);
void rf_dev_capture_shutdown(void);

void rf_dev_capture_begin_frame(void);
void rf_dev_capture_end_frame(void);

void rf_dev_capture_record_draw(const RFGXState* state,
                             const RFShaderConfig* shaderConfig,
                             u64 shaderHash,
                             u8 primitive, u32 vertexOffset, u32 vertCount,
                             const RFGPURenderState* renderState,
                             const RFGPUTexBinding* texBindings, u8 numTexBindings,
                             const RFGPUViewport* viewport);

void rf_dev_capture_trigger(void);
bool rf_dev_capture_is_capturing(void);
void rf_dev_capture_set_dir(const char* dir);

#else

static inline void rf_dev_capture_init(u32 m) { (void)m; }
static inline void rf_dev_capture_shutdown(void) {}
static inline void rf_dev_capture_begin_frame(void) {}
static inline void rf_dev_capture_end_frame(void) {}
static inline void rf_dev_capture_trigger(void) {}
static inline bool rf_dev_capture_is_capturing(void) { return false; }
static inline void rf_dev_capture_set_dir(const char* dir) {}

#endif

#ifdef __cplusplus
}
#endif

#endif
