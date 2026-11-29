#pragma once

#ifndef RAINFALL_RF_POST_PROCESS_H
#define RAINFALL_RF_POST_PROCESS_H

#include "dolphin/types.h"
#include "rainfall/rf_export.h"

#define RF_PP_MAX_UNIFORM_SIZE 256
#define RF_PP_MAX_EFFECTS 16

#define RF_PP_FLAG_NEEDS_DEPTH (1u << 0)

namespace rainfall::postprocess {
struct EffectDesc {
    const char* hlslSource;
    u32         uniformDataSize;
    u32         flags;
    const char* debugName;
};
} // namespace rainfall::postprocess

namespace rainfall::postprocess {
typedef u32 EffectID;
} // namespace rainfall::postprocess
#define RF_PP_EFFECT_INVALID ((rainfall::postprocess::EffectID)0)

namespace rainfall::postprocess {

RF_EXPORT void init(void);
RF_EXPORT void shutdown(void);
RF_EXPORT void beginFrame(void);

RF_EXPORT EffectID registerEffect(const EffectDesc* desc);
RF_EXPORT void unregisterEffect(EffectID id);
RF_EXPORT void setEnabled(EffectID id, bool enabled);
RF_EXPORT bool isEnabled(EffectID id);
RF_EXPORT void* effectGetUniforms(EffectID id);
RF_EXPORT bool isActive(void);
RF_EXPORT bool needsDepth(void);
RF_EXPORT void clearAll(void);

} // namespace rainfall::postprocess

#endif
