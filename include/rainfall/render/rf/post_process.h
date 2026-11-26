#pragma once

#ifndef RAINFALL_RF_POST_PROCESS_H
#define RAINFALL_RF_POST_PROCESS_H

#include "dolphin/types.h"
#include "rainfall/rf_export.h"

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

namespace rainfall::postprocess {

RF_EXPORT void init(void);
RF_EXPORT void shutdown(void);
RF_EXPORT void beginFrame(void);

RF_EXPORT RFPostProcessEffectID registerEffect(const RFPostProcessEffectDesc* desc);
RF_EXPORT void unregisterEffect(RFPostProcessEffectID id);
RF_EXPORT void setEnabled(RFPostProcessEffectID id, bool enabled);
RF_EXPORT bool isEnabled(RFPostProcessEffectID id);
RF_EXPORT void* effectGetUniforms(RFPostProcessEffectID id);
RF_EXPORT bool isActive(void);
RF_EXPORT bool needsDepth(void);
RF_EXPORT void clearAll(void);

} // namespace rainfall::postprocess

#endif
