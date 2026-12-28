#pragma once

#ifndef RAINFALL_RF_CACHE_IO_H
#define RAINFALL_RF_CACHE_IO_H

#include "dolphin/types.h"

#include <cstddef>
#ifndef __cplusplus
#endif

namespace rainfall::gpu {
inline constexpr int kLogFormatVersion = 1;
inline constexpr int kBlobFormatVersion = 1;
} // namespace rainfall::gpu

namespace rainfall {
using CacheLogRecordFn = void (*)(const void* record, void* user);
} // namespace rainfall


namespace rainfall::cache {
u32 crc32(const void* data, size_t len);

u32 logLoad(const char* path, u32 magic, u32 recordSize, CacheLogRecordFn onRecord,
                   void* user);

bool logAppend(const char* path, u32 magic, u32 recordSize, const void* record);

bool logAppendMany(const char* path, u32 magic, u32 recordSize, const void* records,
                          size_t count);

u32 logMerge(const char* srcPath, const char* dstPath, u32 magic, u32 recordSize);

bool blobWrite(const char* path, const void* data, size_t size);

bool blobRead(const char* path, void** outData, size_t* outSize);

void blobFree(void* data);

void blobRemove(const char* path);

bool ensureDir(const char* path);
} // namespace rainfall::cache

#endif
