#pragma once

#ifndef RAINFALL_TEX_DISK_CACHE_C3D_H
#define RAINFALL_TEX_DISK_CACHE_C3D_H

#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RF_TEXDISK_MAGIC   0x58455452u
#define RF_TEXDISK_VERSION 1u

typedef struct RFTexDiskHeader {
    u32 magic;
    u32 version;
    u32 hash;
    u8  picaFormat;
    u8  reserved0;
    u16 srcW;
    u16 srcH;
    u16 potW;
    u16 potH;
    u32 dataBytes;
} RFTexDiskHeader;

void rfTexDiskCacheSetEnabled(int enabled);
void rfTexDiskCacheSetDir(const char* dir);

int rfTexDiskCacheLoad(u32 hash, u8 picaFormat, u16 potW, u16 potH,
                       u8* dst, u32 dstBytes);

void rfTexDiskCacheStore(u32 hash, u8 picaFormat, u16 srcW, u16 srcH,
                         u16 potW, u16 potH, const u8* data, u32 dataBytes);

#ifdef __cplusplus
}
#endif

#endif
