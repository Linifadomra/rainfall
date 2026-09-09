#include "dolphin/gx/GXEnum.h"
#include "etc1_transcode_c3d.h"

#include <array>
#include <cassert>
#include <cstdint>
#include <vector>

namespace {

constexpr u16 kWidth = 8;
constexpr u16 kHeight = 8;
constexpr u32 kTexels = kWidth * kHeight;

u8 expand4(u8 value) { return static_cast<u8>((value << 4) | value); }
u8 expand5(u8 value) { return static_cast<u8>((value << 3) | (value >> 2)); }
u8 expand6(u8 value) { return static_cast<u8>((value << 2) | (value >> 4)); }

u32 mortonIndex8(u32 x, u32 y) {
    return (x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2) |
           ((x & 4) << 2) | ((y & 4) << 3);
}

std::array<u8, 4> unpack(const std::vector<u8>& packed, RFPicaTexFormat fmt,
                         u32 x, u32 y) {
    const u32 index = mortonIndex8(x, y);
    if (fmt == RF_PICA_L8) {
        const u8 value = packed[index];
        return {value, value, value, 255};
    }
    if (fmt == RF_PICA_LA8) {
        const u16 value = reinterpret_cast<const u16*>(packed.data())[index];
        return {static_cast<u8>(value >> 8), static_cast<u8>(value >> 8),
                static_cast<u8>(value >> 8), static_cast<u8>(value)};
    }
    if (fmt == RF_PICA_RGB565) {
        const u16 value = reinterpret_cast<const u16*>(packed.data())[index];
        return {expand5(static_cast<u8>(value >> 11)),
                expand6(static_cast<u8>((value >> 5) & 0x3F)),
                expand5(static_cast<u8>(value & 0x1F)), 255};
    }
    if (fmt == RF_PICA_RGBA4) {
        const u16 value = reinterpret_cast<const u16*>(packed.data())[index];
        return {expand4(static_cast<u8>((value >> 12) & 0xF)),
                expand4(static_cast<u8>((value >> 8) & 0xF)),
                expand4(static_cast<u8>((value >> 4) & 0xF)),
                expand4(static_cast<u8>(value & 0xF))};
    }
    const u32 value = reinterpret_cast<const u32*>(packed.data())[index];
    return {static_cast<u8>(value >> 24), static_cast<u8>(value >> 16),
            static_cast<u8>(value >> 8), static_cast<u8>(value)};
}

void assertRoundTrip(const std::array<u8, kTexels * 4>& rgba,
                     RFPicaTexFormat fmt) {
    std::vector<u8> packed(rfPicaTiledByteSize(fmt, kWidth, kHeight));
    rfPicaPackNative(rgba.data(), kWidth, kHeight, kWidth, kHeight, fmt,
                     packed.data());
    for (u32 y = 0; y < kHeight; y++) {
        for (u32 x = 0; x < kWidth; x++) {
            const u32 offset = (y * kWidth + x) * 4;
            const auto decoded = unpack(packed, fmt, x, y);
            for (u32 c = 0; c < 4; c++) assert(decoded[c] == rgba[offset + c]);
        }
    }
}

}

int main() {
    std::array<u8, kTexels * 4> gray{};
    std::array<u8, kTexels * 4> grayAlpha{};
    std::array<u8, kTexels * 4> rgb565{};
    std::array<u8, kTexels * 4> rgba4{};
    std::array<u8, kTexels * 4> arbitrary{};

    for (u32 i = 0; i < kTexels; i++) {
        const u8 grayValue = static_cast<u8>((i * 17) & 0xFF);
        gray[i * 4 + 0] = grayValue;
        gray[i * 4 + 1] = grayValue;
        gray[i * 4 + 2] = grayValue;
        gray[i * 4 + 3] = 255;

        grayAlpha[i * 4 + 0] = grayValue;
        grayAlpha[i * 4 + 1] = grayValue;
        grayAlpha[i * 4 + 2] = grayValue;
        grayAlpha[i * 4 + 3] = static_cast<u8>((i * 29) & 0xFF);

        rgb565[i * 4 + 0] = expand5(static_cast<u8>(i & 31));
        rgb565[i * 4 + 1] = expand6(static_cast<u8>((i * 3) & 63));
        rgb565[i * 4 + 2] = expand5(static_cast<u8>((i * 5) & 31));
        rgb565[i * 4 + 3] = 255;

        rgba4[i * 4 + 0] = expand4(static_cast<u8>(i & 15));
        rgba4[i * 4 + 1] = expand4(static_cast<u8>((i * 3) & 15));
        rgba4[i * 4 + 2] = expand4(static_cast<u8>((i * 5) & 15));
        rgba4[i * 4 + 3] = expand4(static_cast<u8>((i * 7) & 15));

        arbitrary[i * 4 + 0] = static_cast<u8>(i * 13 + 1);
        arbitrary[i * 4 + 1] = static_cast<u8>(i * 7 + 2);
        arbitrary[i * 4 + 2] = static_cast<u8>(i * 3 + 4);
        arbitrary[i * 4 + 3] = static_cast<u8>(i * 11 + 5);
    }

    assert(rfPicaSelectFormat(GX_TF_I8, gray.data(), kTexels, 0) == RF_PICA_L8);
    assert(rfPicaSelectFormat(GX_TF_IA8, grayAlpha.data(), kTexels, 0) == RF_PICA_LA8);
    assert(rfPicaSelectFormat(GX_TF_RGB565, rgb565.data(), kTexels, 0) == RF_PICA_RGB565);
    assert(rfPicaSelectFormat(GX_TF_RGB565, arbitrary.data(), kTexels, 0) == RF_PICA_RGBA8);
    assert(rfPicaSelectFormat(GX_TF_RGBA8, rgb565.data(), kTexels, 0) == RF_PICA_RGB565);
    assert(rfPicaSelectFormat(GX_TF_RGBA8, rgba4.data(), kTexels, 0) == RF_PICA_RGBA4);
    assert(rfPicaSelectFormat(GX_TF_RGBA8, arbitrary.data(), kTexels, 0) == RF_PICA_RGBA8);
    assert(rfPicaSelectFormat(GX_TF_CMPR, arbitrary.data(), kTexels, 0) == RF_PICA_RGBA8);

    assertRoundTrip(gray, RF_PICA_L8);
    assertRoundTrip(grayAlpha, RF_PICA_LA8);
    assertRoundTrip(rgb565, RF_PICA_RGB565);
    assertRoundTrip(rgba4, RF_PICA_RGBA4);
    assertRoundTrip(arbitrary, RF_PICA_RGBA8);

    RFC3DTexturePlan plan{};
    assert(rfC3DTexturePlanBuild(kWidth, kHeight, arbitrary.data(), GX_TF_RGBA8,
                                 0, 0, &plan));
    assert(plan.fmt == RF_PICA_RGBA8);
    const RFC3DTexturePlan before = plan;
    assert(!rfC3DTexturePlanDowngrade(&plan, arbitrary.data()));
    assert(plan.fmt == before.fmt && plan.srcW == before.srcW &&
           plan.srcH == before.srcH);
    assert(!rfC3DTexturePlanBuild(kWidth, kHeight, arbitrary.data(), GX_TF_RGBA8,
                                  0, 1, &plan));
    return 0;
}
