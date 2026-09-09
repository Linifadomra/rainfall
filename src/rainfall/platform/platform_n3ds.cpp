#ifdef __3DS__

#include "rainfall/platform.h"
#include "rainfall/platform/ctru_compat.h"

namespace {

constexpr const char* kRuntimeRoot = "sdmc:/3ds/cr3ds/";

}

extern "C" const char* rfPlatformGetBasePath(void) { return kRuntimeRoot; }

extern "C" const char* rfPlatformGetPrefPath(const char* org, const char* app) {
    (void)org;
    (void)app;
    return kRuntimeRoot;
}

extern "C" void rfPlatformFree(const char* path) {
    (void)path;
}

extern "C" u64 rfPlatformGetPerformanceCounter(void) {
    return svcGetSystemTick();
}

extern "C" u64 rfPlatformGetPerformanceFrequency(void) {
    return SYSCLOCK_ARM11;
}

extern "C" u64 rfPlatformGetTicks(void) { return osGetTime(); }

extern "C" u64 rfPlatformGetTicksNS(void) {
    const u64 ticks = svcGetSystemTick();
    const u64 seconds = ticks / SYSCLOCK_ARM11;
    const u64 remainder = ticks % SYSCLOCK_ARM11;
    return seconds * 1000000000ULL + (remainder * 1000000000ULL) / SYSCLOCK_ARM11;
}

extern "C" void rfPlatformDelayNS(u64 nanoseconds) {
    constexpr u64 kMaxSigned = 0x7FFFFFFFFFFFFFFFULL;
    const u64 clamped = nanoseconds > kMaxSigned ? kMaxSigned : nanoseconds;
    svcSleepThread(static_cast<__ctru_s64>(clamped));
}

#endif
