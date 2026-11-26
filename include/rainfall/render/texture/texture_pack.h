#pragma once

#ifndef RAINFALL_TEXTURE_PACK_H
#define RAINFALL_TEXTURE_PACK_H

#include "dolphin/types.h"

#include <stdint.h>

#define RF_TEXPACK_DIR_NAME  "mods"
#define RF_TEXPACK_SUBDIR    "texturepacks"
#define RF_TEXPACK_DUMP_DIR  "dump"

namespace rainfall::texpack {

void init(const char* baseDir);
void initCustom(const char* packDir, const char* dumpDir);
void shutdown(void);
void rescan(void);

u32 getPackCount(void);
u32 getTextureCount(void);
const char* getPackName(u32 index);
const char* getRootDir(void);

void setEnabled(int enabled);
int isEnabled(void);

void setDumpEnabled(int enabled);
int isDumpEnabled(void);
const char* getDumpDir(void);

u64 hashImage(const void* imagePtr, u16 width, u16 height, u8 format);

void noteTlutData(u32 tlutIdx, const void* data, u32 byteSize, const u8* rgba, u16 entries);
void noteTlutIndex(u32 tlutIdx, u8 format);
void notePaletteHash(u64 paletteContentHash);

void dumpTexture(const void* imagePtr, u16 width, u16 height, u8 format,
                          u32 tlutIdx, int hasMips,
                          const u8* paletteRGBA, u8 paletteFormat, u16 paletteEntries);

} // namespace rainfall::texpack

#ifdef __cplusplus

namespace rainfall::texpack {

void setPackEnabled(const char* name, bool enabled);
bool isPackEnabled(u32 index);
void setPackOrder(const char* const* names, u32 count);

}
#endif

#endif
