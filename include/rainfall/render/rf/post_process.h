#pragma once

#ifndef RAINFALL_RF_POST_PROCESS_H
#define RAINFALL_RF_POST_PROCESS_H

#include "dolphin/types.h"
#include "rainfall/rf_export.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RF_PP_MAX_UNIFORM_SIZE 256
#define RF_PP_MAX_EFFECTS 16

#define RF_PP_FLAG_NEEDS_DEPTH (1u << 0)

typedef struct RFPostProcessEffectDesc {
    const char* hlslSource;
    u32         uniformDataSize;
    u32         flags;
    const char* debugName;
} RFPostProcessEffectDesc;

typedef u32 RFPostProcessEffectID;
#define RF_PP_EFFECT_INVALID ((RFPostProcessEffectID)0)

RF_EXPORT void rfPostProcessInit(void);
RF_EXPORT void rfPostProcessShutdown(void);
RF_EXPORT void rfPostProcessBeginFrame(void);

RF_EXPORT RFPostProcessEffectID rfPostProcessRegisterEffect(const RFPostProcessEffectDesc* desc);
RF_EXPORT void rfPostProcessUnregisterEffect(RFPostProcessEffectID id);
RF_EXPORT void rfPostProcessSetEnabled(RFPostProcessEffectID id, bool enabled);
RF_EXPORT bool rfPostProcessIsEnabled(RFPostProcessEffectID id);
RF_EXPORT void* rfPostProcessEffectGetUniforms(RFPostProcessEffectID id);
RF_EXPORT bool rfPostProcessIsActive(void);
RF_EXPORT bool rfPostProcessNeedsDepth(void);
RF_EXPORT void rfPostProcessClearAll(void);

#ifdef __cplusplus
}
#endif

#endif
