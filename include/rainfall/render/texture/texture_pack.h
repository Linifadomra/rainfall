#pragma once

#ifndef RAINFALL_TEXTURE_PACK_H
#define RAINFALL_TEXTURE_PACK_H

#include "dolphin/types.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RF_TEXPACK_DIR_NAME  "mods"
#define RF_TEXPACK_SUBDIR    "texturepacks"
#define RF_TEXPACK_DUMP_DIR  "dump"

void rfTexPackInit(const char* baseDir);
void rfTexPackInitCustom(const char* packDir, const char* dumpDir);
void rfTexPackShutdown(void);
void rfTexPackRescan(void);

u32 rfTexPackGetPackCount(void);
u32 rfTexPackGetTextureCount(void);
const char* rfTexPackGetPackName(u32 index);
const char* rfTexPackGetRootDir(void);

void rfTexPackSetEnabled(int enabled);
int rfTexPackIsEnabled(void);

void rfTexPackSetDumpEnabled(int enabled);
int rfTexPackIsDumpEnabled(void);
const char* rfTexPackGetDumpDir(void);

u64 rfTexPackHashImage(const void* imagePtr, u16 width, u16 height, u8 format);

void rfTexPackNoteTlutData(u32 tlutIdx, const void* data, u32 byteSize, const u8* rgba, u16 entries);
void rfTexPackNoteTlutIndex(u32 tlutIdx, u8 format);
void rfTexPackNotePaletteHash(u64 paletteContentHash);

void rfTexPackInvalidateRange(uintptr_t start, uintptr_t end);

void rfTexPackDumpTexture(const void* imagePtr, u16 width, u16 height, u8 format,
                          u32 tlutIdx, int hasMips,
                          const u8* paletteRGBA, u8 paletteFormat, u16 paletteEntries);

#ifdef __cplusplus
}

namespace rainfall::texpack {

void setPackEnabled(const char* name, bool enabled);
bool isPackEnabled(u32 index);
void setPackOrder(const char* const* names, u32 count);

}
#endif

#endif
