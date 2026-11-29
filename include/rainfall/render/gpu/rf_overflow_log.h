#pragma once

#ifndef RAINFALL_RF_OVERFLOW_LOG_H
#define RAINFALL_RF_OVERFLOW_LOG_H

#include "rainfall/log.h"
#include "dolphin/types.h"
#include <chrono>

#ifdef __cplusplus
extern "C" {
#endif

namespace rainfall {
struct OverflowStats {
    u64 drawCommandArrayFull;
    u64 vertexRingExhausted;
    u64 vertexRingGrowFail;
    u64 uniformAllocFail;
    u64 texBindingsAllocFail;
    u64 renderCommandGrowFail;
    u64 vertexUploadClamped;
    u64 efbCopyArrayFull;
    u64 textureDecodeOrCreateFail;
    u64 gpuTextureCreateFail;
    u64 gpuTransferMapFail;
};
} // namespace rainfall

extern rainfall::OverflowStats g_rfOverflowStats;

#ifdef __cplusplus
}
#endif

namespace rainfall::overflowlog {
static inline double overflowMonoSeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}
} // namespace rainfall::overflowlog


/* Stats counters still update at call sites; printing is opt-in for bring-up. */
#ifndef RF_GPU_OVERFLOW_LOG
#define RF_GPU_OVERFLOW_LOG 0
#endif

#if RF_GPU_OVERFLOW_LOG
#define RF_OVERFLOW_WARN(fmt, ...)                                                                 \
    do {                                                                                           \
        static unsigned long long s_rfOvfCnt = 0;                                                  \
        static double s_rfOvfLast = 0.0;                                                           \
        ++s_rfOvfCnt;                                                                              \
        double _rfOvfNow = rainfall::overflowlog::overflowMonoSeconds();                                                \
        if (_rfOvfNow - s_rfOvfLast >= 1.0) {                                                      \
            rainfall::logging::warn("overflow", fmt " (x%llu since last report)", ##__VA_ARGS__,                   \
                    s_rfOvfCnt);                                                                   \
            s_rfOvfLast = _rfOvfNow;                                                               \
            s_rfOvfCnt = 0;                                                                        \
        }                                                                                          \
    } while (0)
#else
#define RF_OVERFLOW_WARN(...) do { } while (0)
#endif

#endif
