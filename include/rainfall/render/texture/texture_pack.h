#pragma once

#ifndef RAINFALL_TEXTURE_PACK_H
#define RAINFALL_TEXTURE_PACK_H

#include "dolphin/types.h"

#include <cstdint>
#include <string>
#include <vector>

namespace rainfall::texpack {
inline constexpr const char* kDirName = "mods";
inline constexpr const char* kSubdir = "texturepacks";
inline constexpr const char* kDumpDir = "dump";
} // namespace rainfall::texpack

namespace rainfall::texpack {

struct PackInfo {
    std::string name;
    u32 textureCount;
    bool enabled;
};

void init(const char* baseDir);
void initAsync(const char* baseDir);
void initCustom(const char* packDir, const char* dumpDir);
void initCustomAsync(const char* packDir, const char* dumpDir);
void shutdown();
void rescan();
void rescanAsync();
bool isScanning();
void waitForScan();
u64 getScanGeneration();

u32 getPackCount();
u32 getTextureCount();
const char* getPackName(u32 index);
const char* getRootDir();
std::vector<PackInfo> listPacks();
std::string copyRootDir();
std::string copyDumpDir();

void setEnabled(int enabled);
int isEnabled();

void setDumpEnabled(int enabled);
int isDumpEnabled();
const char* getDumpDir();

u64 hashImage(const void* imagePtr, u16 width, u16 height, u8 format);

bool findReplacementFile(const void* imagePtr, u16 width, u16 height, u8 format,
                         const void* palettePtr, u32 paletteBytes,
                         std::string& outPath);

bool loadReplacementRgba(const void* imagePtr, u16 width, u16 height, u8 format,
                         const void* palettePtr, u32 paletteBytes,
                         std::vector<u8>& outRgba, u32& outWidth, u32& outHeight);

void noteTlutData(u32 tlutIdx, const void* data, u32 byteSize, const u8* rgba, u16 entries);
void noteTlutIndex(u32 tlutIdx, u8 format);
void notePaletteHash(u64 paletteContentHash);

struct MipStats {
    u32 total;
    u32 withMips;
};

struct MipPolicy {
    bool disableMips;
    s32 forceLevel;
};

MipPolicy getMipPolicy();
void setMipPolicy(const MipPolicy& policy);
void getMipStats(MipStats* out);
void adjustSampler(const void* gpuTexture, u8* minFilter, f32* minLOD, f32* maxLOD);

void dumpTexture(const void* imagePtr, u16 width, u16 height, u8 format,
                          u32 tlutIdx, int hasMips,
                          const u8* paletteRGBA, u8 paletteFormat, u16 paletteEntries);

} // namespace rainfall::texpack

#ifdef __cplusplus

namespace rainfall::texpack {

void setPackEnabled(const char* name, bool enabled);
bool isPackEnabled(u32 index);
void setPackOrder(const char* const* names, u32 count);

struct CustomPackDir {
    const char* name;
    const char* path;
};

void setCustomPackDirs(const CustomPackDir* packs, u32 count);

}
#endif

#endif
