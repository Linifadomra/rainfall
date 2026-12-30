#pragma once

#ifndef RAINFALL_TEXTURE_DECODE_H
#define RAINFALL_TEXTURE_DECODE_H

#include <dolphin/types.h>
#include <dolphin/gx/GXEnum.h>

namespace Rainfall {

void getTexBlockSize(u8 format, u32* blockW, u32* blockH);
u32 getTexBytesPerPixel(u8 format);
bool isTexFormatPaletted(u8 format);

bool decodeTexture(const u8* src, u8* dst, u16 width, u16 height,
                   u8 format, const u8* palette = nullptr,
                   u8 palFmt = 0, u16 palEntries = 0);

u32 getMipByteSize(u8 format, u16 width, u16 height);
u32 getMipByteOffset(u8 format, u16 baseW, u16 baseH, int mipLevel);

void decodeI4(const u8* src, u8* dst, u16 width, u16 height);
void decodeI8(const u8* src, u8* dst, u16 width, u16 height);
void decodeC4ToR8(const u8* src, u8* dst, u16 width, u16 height);
void decodeI4ToR8(const u8* src, u8* dst, u16 width, u16 height);
void decodeI8ToR8(const u8* src, u8* dst, u16 width, u16 height);
void decodeIA4ToRG8(const u8* src, u8* dst, u16 width, u16 height);
void decodeIA8ToRG8(const u8* src, u8* dst, u16 width, u16 height);
void decodeIA4(const u8* src, u8* dst, u16 width, u16 height);
void decodeIA8(const u8* src, u8* dst, u16 width, u16 height);
void decodeRGB565(const u8* src, u8* dst, u16 width, u16 height);
void decodeRGB5A3(const u8* src, u8* dst, u16 width, u16 height);
void decodeRGBA8(const u8* src, u8* dst, u16 width, u16 height);
void decodeCMPR(const u8* src, u8* dst, u16 width, u16 height);

void decodeC4(const u8* src, u8* dst, u16 width, u16 height,
              const u8* palette, u8 palFmt, u16 palEntries);
void decodeC8(const u8* src, u8* dst, u16 width, u16 height,
              const u8* palette, u8 palFmt, u16 palEntries);
void decodeC14X2(const u8* src, u8* dst, u16 width, u16 height,
                 const u8* palette, u8 palFmt, u16 palEntries);

void decodePaletteIA8(const u8* src, u8* dst, u16 count);
void decodePaletteRGB565(const u8* src, u8* dst, u16 count);
void decodePaletteRGB5A3(const u8* src, u8* dst, u16 count);

void decodeRGB5A3Color(u16 color, u8* r, u8* g, u8* b, u8* a);

}

#endif
