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
using EffectID = u32;
} // namespace rainfall::postprocess
#define RF_PP_EFFECT_INVALID ((rainfall::postprocess::EffectID)0)

namespace rainfall::postprocess {

RF_EXPORT void init();
RF_EXPORT void shutdown();
RF_EXPORT void beginFrame();

RF_EXPORT EffectID registerEffect(const EffectDesc* desc);
RF_EXPORT void unregisterEffect(EffectID id);
RF_EXPORT void setEnabled(EffectID id, bool enabled);
RF_EXPORT bool isEnabled(EffectID id);
RF_EXPORT void* effectGetUniforms(EffectID id);
RF_EXPORT bool isActive();
RF_EXPORT bool needsDepth();
RF_EXPORT void clearAll();

} // namespace rainfall::postprocess

#endif
