#pragma once

#ifndef RF_DEV_VALIDATE_H
#define RF_DEV_VALIDATE_H

#include "dolphin/types.h"
#include "rainfall/render/gx_internal/state.h"

namespace rainfall::dev {
inline constexpr int kValidateMaxMessages = 32;
inline constexpr int kValidateMsgSize = 256;
} // namespace rainfall::dev

namespace rainfall::dev {
struct ValidationResult {
    u32 errorCount;
    u32 warningCount;
    char errors[kValidateMaxMessages][kValidateMsgSize];
    char warnings[kValidateMaxMessages][kValidateMsgSize];
};
} // namespace rainfall::dev

#if RAINFALL_DEV_MODE

namespace rainfall::dev {

rainfall::dev::ValidationResult validateDrawState(const rainfall::gx::State* state, u32 drawIndex);

bool isGarbageU32(u32 val);
bool isGarbageF32(f32 val);
bool isGarbagePtr(const void* ptr);
bool isGarbageMtx34(const f32 mtx[3][4]);
bool isGarbageMtx44(const f32 mtx[4][4]);

} // namespace rainfall::dev

#else

namespace rainfall::dev {

static inline bool isGarbageU32(u32 val) { (void)val; return false; }
static inline bool isGarbageF32(f32 val) { (void)val; return false; }
static inline bool isGarbagePtr(const void* ptr) { (void)ptr; return false; }

} // namespace rainfall::dev

#endif

#endif
