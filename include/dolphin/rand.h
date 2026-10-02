#ifndef PC_DOLPHIN_RAND_H
#define PC_DOLPHIN_RAND_H

#include "dolphin/types.h"
#include <stdlib.h>

#ifdef __cplusplus
extern "C" {
#endif

static inline f32 randFloat() {
    return (f32)rand() / (f32)RAND_MAX;
}

#define RAND_FLOAT_RANGE(center, range) ((center) + (randFloat() * 2.0f - 1.0f) * (range))

static inline int randInt(int n) {
    return (int)(randFloat() * (f32)n);
}

static inline f32 randWeightFloat(f32 weight) {
    return randFloat() * weight;
}

#ifdef __cplusplus
}
#endif

#endif // PC_DOLPHIN_RAND_H
