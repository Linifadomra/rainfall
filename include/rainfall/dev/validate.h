#pragma once

#ifndef RF_DEV_VALIDATE_H
#define RF_DEV_VALIDATE_H

#include "dolphin/types.h"
#include "rainfall/render/gx_internal/state.h"

#define RF_VALIDATE_MAX_MESSAGES 32
#define RF_VALIDATE_MSG_SIZE     256

typedef struct RFDevValidationResult {
    u32 errorCount;
    u32 warningCount;
    char errors[RF_VALIDATE_MAX_MESSAGES][RF_VALIDATE_MSG_SIZE];
    char warnings[RF_VALIDATE_MAX_MESSAGES][RF_VALIDATE_MSG_SIZE];
} RFDevValidationResult;

#if RAINFALL_DEV_MODE

namespace rainfall::dev {

RFDevValidationResult validateDrawState(const RFGXState* state, u32 drawIndex);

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
