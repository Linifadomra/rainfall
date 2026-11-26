#pragma once

#ifndef RAINFALL_GPU_HASH_H
#define RAINFALL_GPU_HASH_H

#include "dolphin/types.h"
#include <stddef.h>

namespace rainfall::hash {
inline u64 hashFnv1a(const void* data, size_t len) {
    const u8* bytes = (const u8*)data;
    u64 hash = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < len; i++) {
        hash ^= bytes[i];
        hash *= 0x100000001b3ULL;
    }
    return hash;
}
} // namespace rainfall::hash


#endif
