#include "cafe/gx2/GX2AddrLib.h"

#include <algorithm>

namespace Cafe {
namespace GX2 {

namespace {

constexpr u32 kBanks = 4;
constexpr u32 kBankBits = 2;
constexpr u32 kPipes = 2;
constexpr u32 kPipeBits = 1;
constexpr u32 kPipeInterleaveBytes = 256;
constexpr u32 kPipeInterleaveBits = 8;
constexpr u32 kRowSize = 2048;
constexpr u32 kSwapSize = 256;
constexpr u32 kSplitSize = 2048;
constexpr u32 kMicroTilePixels = 64;

u32 surfaceThickness(u32 tileMode) {
    switch (tileMode) {
        case 3: case 7: case 11: case 13: case 15: return 4;
        case 16: case 17: return 8;
        default: return 1;
    }
}

bool isThickMacroTiled(u32 tileMode) {
    return tileMode == 7 || tileMode == 11 || tileMode == 13 || tileMode == 15;
}

bool isBankSwapped(u32 tileMode) {
    return tileMode == 8 || tileMode == 9 || tileMode == 10 || tileMode == 11 ||
           tileMode == 14 || tileMode == 15;
}

u32 macroTileAspectRatio(u32 tileMode) {
    if (tileMode == 5 || tileMode == 9) return 2;
    if (tileMode == 6 || tileMode == 10) return 4;
    return 1;
}

u32 pixelIndexWithinMicroTile(u32 x, u32 y, u32 bpp) {
    u32 bit0, bit1, bit2, bit3, bit4, bit5;
    const u32 x0 = x & 1, x1 = (x >> 1) & 1, x2 = (x >> 2) & 1;
    const u32 y0 = y & 1, y1 = (y >> 1) & 1, y2 = (y >> 2) & 1;

    switch (bpp) {
        case 8:
            bit0 = x0; bit1 = x1; bit2 = x2; bit3 = y1; bit4 = y0; bit5 = y2;
            break;
        case 16:
            bit0 = x0; bit1 = x1; bit2 = x2; bit3 = y0; bit4 = y1; bit5 = y2;
            break;
        case 64:
            bit0 = x0; bit1 = y0; bit2 = x1; bit3 = x2; bit4 = y1; bit5 = y2;
            break;
        case 128:
            bit0 = y0; bit1 = x0; bit2 = x1; bit3 = x2; bit4 = y1; bit5 = y2;
            break;
        default:
            bit0 = x0; bit1 = x1; bit2 = y0; bit3 = x2; bit4 = y1; bit5 = y2;
            break;
    }

    return (bit5 << 5) | (bit4 << 4) | (bit3 << 3) | (bit2 << 2) | (bit1 << 1) | bit0;
}

u64 linearOffset(u32 x, u32 y, u32 bpp, u32 pitch) {
    return (u64(y) * pitch + x) * bpp / 8;
}

u64 microTiledOffset(u32 x, u32 y, u32 bpp, u32 pitch, u32 tileMode) {
    const u64 thickness = tileMode == 3 ? 4 : 1;
    const u64 microTileBytes = (kMicroTilePixels * thickness * bpp + 7) / 8;
    const u64 microTilesPerRow = pitch >> 3;
    const u64 tileOffset = microTileBytes * ((x >> 3) + (y >> 3) * microTilesPerRow);
    const u64 pixelOffset = u64(bpp) * pixelIndexWithinMicroTile(x, y, bpp) >> 3;
    return pixelOffset + tileOffset;
}

u32 bankFromCoord(u32 x, u32 y) {
    const u32 bit0 = ((y / (16 * kPipes)) ^ (x >> 3)) & 1;
    return bit0 | 2 * (((y / (8 * kPipes)) ^ (x >> 4)) & 1);
}

u32 bankSwappedWidth(u32 tileMode, u32 bpp, u32 pitch) {
    if (!isBankSwapped(tileMode)) return 0;

    u32 numSamples = 1;
    const u32 bytesPerSample = 8 * bpp;
    const u32 samplesPerTile = kSplitSize / bytesPerSample;
    const u32 slicesPerTile = std::max(1u, numSamples / samplesPerTile);

    if (isThickMacroTiled(tileMode)) numSamples = 4;

    const u32 bytesPerTileSlice = numSamples * bytesPerSample / slicesPerTile;
    const u32 factor = macroTileAspectRatio(tileMode);
    const u32 swapTiles = std::max(1u, (kSwapSize >> 1) / bpp);

    const u32 swapWidth = swapTiles * 8 * kBanks;
    const u32 heightBytes = numSamples * factor * kPipes * bpp / slicesPerTile;
    const u32 swapMax = kPipes * kBanks * kRowSize / heightBytes;
    const u32 swapMin = kPipeInterleaveBytes * 8 * kBanks / bytesPerTileSlice;

    u32 width = std::min(swapMax, std::max(swapMin, swapWidth));
    while (width >= 2 * pitch) width >>= 1;
    return width;
}

u64 macroTiledOffset(u32 x, u32 y, u32 bpp, u32 pitch, u32 height, u32 tileMode,
                     u32 pipeSwizzle, u32 bankSwizzle) {
    const u32 thickness = surfaceThickness(tileMode);
    const u64 microTileBits = u64(bpp) * thickness * kMicroTilePixels;
    const u64 microTileBytes = (microTileBits + 7) / 8;

    u64 elemOffset = u64(bpp) * pixelIndexWithinMicroTile(x, y, bpp);

    u64 numSamples = 1;
    u64 sampleSlice = 0;
    if (microTileBytes > kSplitSize) {
        const u64 samplesPerSlice = kSplitSize / microTileBytes;
        const u64 numSampleSplits = std::max<u64>(1, 1 / samplesPerSlice);
        numSamples = samplesPerSlice;
        sampleSlice = elemOffset / (microTileBits / numSampleSplits);
        elemOffset %= microTileBits / numSampleSplits;
    }
    elemOffset = (elemOffset + 7) / 8;

    u64 pipe = ((y >> 3) ^ (x >> 3)) & 1;
    u64 bank = bankFromCoord(x, y);

    u64 bankPipe = pipe + kPipes * bank;
    const u64 swizzle = pipeSwizzle + kPipes * bankSwizzle;
    bankPipe ^= kPipes * sampleSlice * ((kBanks >> 1) + 1) ^ swizzle;
    bankPipe %= kPipes * kBanks;
    pipe = bankPipe % kPipes;
    bank = bankPipe / kPipes;

    const u64 sliceBytes = (u64(height) * pitch * thickness * bpp * numSamples + 7) / 8;
    const u64 sliceOffset = sliceBytes * (sampleSlice / thickness);

    u64 macroTilePitch = 8 * kBanks;
    u64 macroTileHeight = 8 * kPipes;
    if (tileMode == 5 || tileMode == 9) {
        macroTilePitch >>= 1;
        macroTileHeight *= 2;
    } else if (tileMode == 6 || tileMode == 10) {
        macroTilePitch >>= 2;
        macroTileHeight *= 4;
    }

    const u64 macroTilesPerRow = pitch / macroTilePitch;
    const u64 macroTileBytes =
        (numSamples * thickness * bpp * macroTileHeight * macroTilePitch + 7) / 8;
    const u64 macroTileIndexX = x / macroTilePitch;
    const u64 macroTileIndexY = y / macroTileHeight;
    const u64 macroTileOffset =
        (macroTileIndexX + macroTilesPerRow * macroTileIndexY) * macroTileBytes;

    if (isBankSwapped(tileMode)) {
        static const u32 bankSwapOrder[] = {0, 1, 3, 2, 6, 7, 5, 4, 0, 0};
        const u64 swapWidth = bankSwappedWidth(tileMode, bpp, pitch);
        const u64 swapIndex = macroTilePitch * macroTileIndexX / swapWidth;
        bank ^= bankSwapOrder[swapIndex & (kBanks - 1)];
    }

    const u64 groupMask = (1 << kPipeInterleaveBits) - 1;
    const u64 swizzleBits = kBankBits + kPipeBits;
    const u64 totalOffset = elemOffset + ((macroTileOffset + sliceOffset) >> swizzleBits);

    const u64 offsetHigh = (totalOffset & ~groupMask) << swizzleBits;
    const u64 offsetLow = totalOffset & groupMask;
    const u64 pipeBits = pipe << kPipeInterleaveBits;
    const u64 bankBits = bank << (kPipeBits + kPipeInterleaveBits);

    return bankBits | pipeBits | offsetLow | offsetHigh;
}

}

u64 surfaceElementOffset(u32 x, u32 y, u32 bitsPerElement, u32 pitch, u32 height,
                         u32 tileMode, u32 swizzle) {
    if (tileMode == 0 || tileMode == 1 || tileMode == 16) {
        return linearOffset(x, y, bitsPerElement, pitch);
    }
    if (tileMode == 2 || tileMode == 3) {
        return microTiledOffset(x, y, bitsPerElement, pitch, tileMode);
    }
    return macroTiledOffset(x, y, bitsPerElement, pitch, height, tileMode,
                            (swizzle >> 8) & 1, (swizzle >> 9) & 3);
}

}
}
