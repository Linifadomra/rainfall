#pragma once

#ifndef RF_DEV_VALIDATE_H
#define RF_DEV_VALIDATE_H

#include "dolphin/types.h"
#include "rainfall/render/gx_internal/state.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RF_VALIDATE_MAX_MESSAGES 32
#define RF_VALIDATE_MSG_SIZE     256

typedef struct RFDevValidationResult {
    u32 errorCount;
    u32 warningCount;
    char errors[RF_VALIDATE_MAX_MESSAGES][RF_VALIDATE_MSG_SIZE];
    char warnings[RF_VALIDATE_MAX_MESSAGES][RF_VALIDATE_MSG_SIZE];
} RFDevValidationResult;

#if RAINFALL_DEV_MODE

RFDevValidationResult rfDevValidateDrawState(const RFGXState* state, u32 drawIndex);

bool rfDevIsGarbageU32(u32 val);
bool rfDevIsGarbageF32(f32 val);
bool rfDevIsGarbagePtr(const void* ptr);
bool rfDevIsGarbageMtx34(const f32 mtx[3][4]);
bool rfDevIsGarbageMtx44(const f32 mtx[4][4]);

#else

static inline bool rfDevIsGarbageU32(u32 val) { (void)val; return false; }
static inline bool rfDevIsGarbageF32(f32 val) { (void)val; return false; }
static inline bool rfDevIsGarbagePtr(const void* ptr) { (void)ptr; return false; }

#endif

#ifdef __cplusplus
}
#endif

#endif
