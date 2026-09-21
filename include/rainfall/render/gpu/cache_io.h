#pragma once

#ifndef RAINFALL_RF_CACHE_IO_H
#define RAINFALL_RF_CACHE_IO_H

#include "dolphin/types.h"

#include <stddef.h>
#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define RF_CACHE_LOG_FORMAT_VERSION 1
#define RF_CACHE_BLOB_FORMAT_VERSION 1

typedef void (*RFCacheLogRecordFn)(const void* record, void* user);

u32 rfCacheCrc32(const void* data, size_t len);

u32 rfCacheLogLoad(const char* path, u32 magic, u32 recordSize, RFCacheLogRecordFn onRecord,
                   void* user);

bool rfCacheLogAppend(const char* path, u32 magic, u32 recordSize, const void* record);

bool rfCacheLogAppendMany(const char* path, u32 magic, u32 recordSize, const void* records,
                          size_t count);

u32 rfCacheLogMerge(const char* srcPath, const char* dstPath, u32 magic, u32 recordSize);

bool rfCacheBlobWrite(const char* path, const void* data, size_t size);

bool rfCacheBlobRead(const char* path, void** outData, size_t* outSize);

void rfCacheBlobFree(void* data);

#ifdef __cplusplus
}
#endif

#endif
