#include "rainfall/extras/bloom_blur/bloom_blur.h"
#include "rainfall/extras/bloom_blur/bloom_blur_internal.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace {

constexpr u16 kMaxBloomWidth = 160;
constexpr u16 kMaxBloomHeight = 112;
constexpr int kMaxRadius = 32;

std::atomic<bool> s_enabled{false};

}

extern "C" void rfBloomBlur_SetEnabled(int enabled) {
    s_enabled.store(enabled != 0);
}

int rfBloomBlurRadius(u16 dstW, u16 dstH, u16 capW) {
    if (!s_enabled.load() || dstW == 0 || dstW > kMaxBloomWidth || dstH > kMaxBloomHeight) {
        return 0;
    }
    return std::min((int)std::lround((float)capW / (float)dstW), kMaxRadius);
}
