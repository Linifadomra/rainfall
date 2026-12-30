#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdarg.h>
#include <atomic>
#include <mutex>
#include <stdint.h>
#include <array>

#ifdef __SWITCH__
#include <switch.h>
#endif

#ifdef _WIN32
#include "rainfall/utility/pc_windows.h"
#else
#include <unistd.h>
#include <pthread.h>
#include <sched.h>
#ifndef __SWITCH__
#include <sys/mman.h>
#endif
#endif

#include "dolphin/os.h"
#include "dolphin/base/PPCArch.h"
#include <rainfall/dbg.h>
#include "rainfall/heap_diag.h"
#include "rainfall/utility/memory_range.h"
#include "rainfall/log.h"

#include "dolphin/pad.h"
#include "dolphin/mtx.h"
#include "dolphin/gx.h"

#include "dolphin/demo/DEMOInit.h"
#include "dolphin/demo/DEMOStats.h"

#include <rainfall/platform/pc.h>
#include <rainfall/platform.h>
#include <rainfall/input/gamepad.h>
#include <rainfall/platform/macros.h>
#include <rainfall/input/hooks.h>
#include <rainfall/os/reset.h>

#include "os/__os.hpp"

static std::atomic<u32> g_interruptDisableCount{0};
static std::atomic<u32> g_interruptCallbackDepth{0};
static thread_local u32 t_interruptCallbackDepth = 0;

static void decrementInterruptDisableCount() {
    u32 cur = g_interruptDisableCount.load(std::memory_order_acquire);
    while (cur > 0) {
        if (g_interruptDisableCount.compare_exchange_weak(
                cur, cur - 1, std::memory_order_seq_cst, std::memory_order_acquire)) {
            if (cur == 1) {
                rainfall::os::notifyAlarmInterruptsEnabled();
            }
            return;
        }
    }
}

struct ThreadInterruptState {
    std::atomic<bool> localDisabled{false};
    std::atomic<bool>* slot = &localDisabled;

    ~ThreadInterruptState() {
        if (slot->exchange(false, std::memory_order_acq_rel)) {
            decrementInterruptDisableCount();
        }
    }
};

static thread_local ThreadInterruptState t_interruptState;

static bool PC_IsCurrentInterruptCallbackThread() {
    return t_interruptCallbackDepth != 0;
}

static void PC_WaitForInterruptCallbackIdle() {
    while (!PC_IsCurrentInterruptCallbackThread() &&
           g_interruptCallbackDepth.load(std::memory_order_seq_cst) != 0) {
        if (rainfall::os::isCurrentOSThreadCancelled()) {
            OSExitThread(nullptr);
        }
#ifdef __SWITCH__
        svcSleepThread(1000);
#elif defined(_WIN32)
        Sleep(0);
#else
#if !defined(__ANDROID__)
        pthread_testcancel();
#endif
        sched_yield();
#endif
    }
}

// todo: move to OSTime.c

OSTime OSGetTime() {
    return wallClockTicks_PC();
}

OSTick OSGetTick() {
    return (OSTick)(OSGetTime() & 0xFFFFFFFF);
}

namespace {
constexpr int64_t kDays1970To2000 = 10957;

// Proleptic Gregorian civil-date conversions (avoids 32-bit time_t limits and static localtime state).
int64_t daysFromCivil(int64_t y, int m, int d) {
    y -= (m <= 2) ? 1 : 0;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const int64_t yoe = y - era * 400;
    const int64_t doy = (153 * (static_cast<int64_t>(m) + (m > 2 ? -3 : 9)) + 2) / 5 + static_cast<int64_t>(d) - 1;
    const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

void civilFromDays(int64_t z, int& y, int& m, int& d) {
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const int64_t doe = z - era * 146097;
    const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t yBase = yoe + era * 400;
    const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int64_t mp = (5 * doy + 2) / 153;
    d = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
    m = static_cast<int>(mp + (mp < 10 ? 3 : -9));
    y = static_cast<int>(yBase + (m <= 2 ? 1 : 0));
}
} // namespace

void OSTicksToCalendarTime(OSTime ticks, OSCalendarTime* td) {
    if (!td) {
        return;
    }
    memset(td, 0, sizeof(OSCalendarTime));

    const int64_t tps = static_cast<int64_t>(OS_TIMER_CLOCK);
    int64_t totalSecs = static_cast<int64_t>(ticks) / tps;
    int64_t remTicks = static_cast<int64_t>(ticks) % tps;
    if (remTicks < 0) {
        remTicks += tps;
        --totalSecs;
    }

    int64_t totalDays = totalSecs / static_cast<int64_t>(SECS_IN_DAY);
    int64_t secOfDay = totalSecs % static_cast<int64_t>(SECS_IN_DAY);
    if (secOfDay < 0) {
        secOfDay += static_cast<int64_t>(SECS_IN_DAY);
        --totalDays;
    }

    const int64_t unixDays = totalDays + kDays1970To2000;
    int y = 2000;
    int m = 1;
    int d = 1;
    civilFromDays(unixDays, y, m, d);

    // 2000-01-01 (totalDays == 0) was Saturday (wday == 6, Sunday == 0).
    int wday = static_cast<int>((totalDays + 6) % WEEK_DAY_MAX);
    if (wday < 0) {
        wday += WEEK_DAY_MAX;
    }

    td->sec = static_cast<int>(secOfDay % SECS_IN_MIN);
    td->min = static_cast<int>((secOfDay / SECS_IN_MIN) % 60);
    td->hour = static_cast<int>(secOfDay / SECS_IN_HOUR);
    td->mday = d;
    td->mon = m - 1;
    td->year = y;
    td->wday = wday;
    td->yday = static_cast<int>(unixDays - daysFromCivil(y, 1, 1));
    td->msec = static_cast<int>(OS_TICKS_TO_MSEC(remTicks) % MSEC_MAX);
    td->usec = static_cast<int>(OS_TICKS_TO_USEC(remTicks) % USEC_MAX);
}

OSTime OSCalendarTimeToTicks(OSCalendarTime* td) {
    if (!td) {
        return 0;
    }

    int64_t ovMon = static_cast<int64_t>(td->mon) / MONTH_MAX;
    int64_t mon = static_cast<int64_t>(td->mon) - ovMon * MONTH_MAX;
    if (mon < 0) {
        mon += MONTH_MAX;
        --ovMon;
    }

    const int64_t year = static_cast<int64_t>(td->year) + ovMon;
    const int64_t days2000 =
        daysFromCivil(year, static_cast<int>(mon) + 1, 1) +
        (static_cast<int64_t>(td->mday) - 1) -
        kDays1970To2000;

    const int64_t secs =
        days2000 * static_cast<int64_t>(SECS_IN_DAY) +
        static_cast<int64_t>(td->hour) * static_cast<int64_t>(SECS_IN_HOUR) +
        static_cast<int64_t>(td->min) * static_cast<int64_t>(SECS_IN_MIN) +
        static_cast<int64_t>(td->sec);

    return OS_SEC_TO_TICKS(secs) +
           OS_MSEC_TO_TICKS(td->msec) +
           OS_USEC_TO_TICKS(td->usec);
}

// TODO: move to OSArena.c

namespace rainfall::os {
inline constexpr size_t kMem1ArenaSize = 256u * 1024u * 1024u;
inline constexpr size_t kMem2ArenaSize = 64u * 1024u * 1024u;
} // namespace rainfall::os

namespace rainfall::os {
struct ArenaBounds {
    void* mem1Lo;
    void* mem1Hi;
    void* mem2Lo;
    void* mem2Hi;
};
} // namespace rainfall::os

#if defined(__SWITCH__)
static std::array<std::byte, rainfall::os::kMem1ArenaSize> s_arena;
static std::array<std::byte, rainfall::os::kMem2ArenaSize> s_arena2;
#endif

namespace rainfall::os {
static void* allocateArena(size_t size) {
#if defined(__SWITCH__)
    return size == kMem1ArenaSize ? (void*)s_arena.data() : (void*)s_arena2.data();
#elif defined(_WIN32)
    return VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
    void* mem = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return mem == MAP_FAILED ? nullptr : mem;
#endif
}

static ArenaBounds createArenas() {
    void* mem1 = allocateArena(kMem1ArenaSize);
    void* mem2 = allocateArena(kMem2ArenaSize);
    if (!mem1 || !mem2) {
        rainfall::logging::error("os", "failed to allocate game memory arenas (%zu + %zu bytes)",
                                 kMem1ArenaSize, kMem2ArenaSize);
        abort();
    }
    rainfall::memoryrange::registerReadableRange(mem1, kMem1ArenaSize);
    rainfall::memoryrange::registerReadableRange(mem2, kMem2ArenaSize);
    ArenaBounds bounds;
    bounds.mem1Lo = mem1;
    bounds.mem1Hi = (u8*)mem1 + kMem1ArenaSize;
    bounds.mem2Lo = mem2;
    bounds.mem2Hi = (u8*)mem2 + kMem2ArenaSize;
    return bounds;
}

static ArenaBounds& arenas() {
    static ArenaBounds bounds = createArenas();
    return bounds;
}
} // namespace rainfall::os

void* OSGetMEM1ArenaLo() { return rainfall::os::arenas().mem1Lo; }
void* OSGetMEM1ArenaHi() { return rainfall::os::arenas().mem1Hi; }

void* OSGetArenaLo() { return rainfall::os::arenas().mem1Lo; }
void* OSGetArenaHi() { return rainfall::os::arenas().mem1Hi; }

void OSSetMEM1ArenaLo(void* addr) { rainfall::os::arenas().mem1Lo = addr; }
void OSSetMEM1ArenaHi(void* addr) { rainfall::os::arenas().mem1Hi = addr; }

void OSSetArenaLo(void* addr) { rainfall::os::arenas().mem1Lo = addr; }
void OSSetArenaHi(void* addr) { rainfall::os::arenas().mem1Hi = addr; }

void* OSGetMEM2ArenaLo() { return rainfall::os::arenas().mem2Lo; }
void* OSGetMEM2ArenaHi() { return rainfall::os::arenas().mem2Hi; }

void OSSetMEM2ArenaLo(void* addr) { rainfall::os::arenas().mem2Lo = addr; }
void OSSetMEM2ArenaHi(void* addr) { rainfall::os::arenas().mem2Hi = addr; }

// TODO: move to OSInterrupt.c

BOOL OSDisableInterrupts() {
    const bool wasDisabled = t_interruptState.slot->load(std::memory_order_acquire);
    if (!wasDisabled) {
        // Increment global count before marking slot true so forced termination
        // can never cause an underflow when draining the slot.
        g_interruptDisableCount.fetch_add(1, std::memory_order_seq_cst);
        t_interruptState.slot->store(true, std::memory_order_release);
    }
    PC_WaitForInterruptCallbackIdle();
    return wasDisabled ? FALSE : TRUE;
}

BOOL OSEnableInterrupts() {
    const bool wasDisabled = t_interruptState.slot->exchange(false, std::memory_order_acq_rel);
    if (wasDisabled) {
        decrementInterruptDisableCount();
    }
    return wasDisabled ? FALSE : TRUE;
}

BOOL OSRestoreInterrupts(BOOL enable) {
    if (enable) {
        return OSEnableInterrupts();
    }
    return OSDisableInterrupts();
}

extern "C" BOOL PC_BeginInterruptCallback() {
    if (g_interruptDisableCount.load(std::memory_order_seq_cst) != 0) {
        return FALSE;
    }

    g_interruptCallbackDepth.fetch_add(1, std::memory_order_seq_cst);
    if (g_interruptDisableCount.load(std::memory_order_seq_cst) != 0) {
        g_interruptCallbackDepth.fetch_sub(1, std::memory_order_seq_cst);
        return FALSE;
    }

    ++t_interruptCallbackDepth;
    return TRUE;
}

extern "C" void PC_EndInterruptCallback() {
    if (t_interruptCallbackDepth > 0) {
        --t_interruptCallbackDepth;
        g_interruptCallbackDepth.fetch_sub(1, std::memory_order_seq_cst);
    }
}

extern "C" BOOL PC_AreInterruptsEnabled() {
    return g_interruptDisableCount.load(std::memory_order_acquire) == 0 ? TRUE : FALSE;
}

static std::atomic<rainfall::os::ResetSystemCallbackFn> g_resetSystemCallback{nullptr};
static std::atomic<rainfall::os::ResetButtonQueryFn> g_resetButtonQuery{nullptr};
static std::atomic<u32> g_resetCode{0};
static std::mutex g_saveRegionMutex;
static void* g_saveRegionStart = nullptr;
static void* g_saveRegionEnd = nullptr;

namespace rainfall::os {

bool isInterruptDisabledByCurrentThread() {
    return t_interruptState.slot->load(std::memory_order_acquire);
}

void bindThreadInterruptSlot(std::atomic<bool>* slot) {
    t_interruptState.slot = slot ? slot : &t_interruptState.localDisabled;
}

void releaseThreadInterruptSlot(std::atomic<bool>* slot) {
    if (slot && slot->exchange(false, std::memory_order_acq_rel)) {
        decrementInterruptDisableCount();
    }
}

void setResetSystemCallback(ResetSystemCallbackFn fn) {
    g_resetSystemCallback.store(fn, std::memory_order_release);
}

void setResetButtonQuery(ResetButtonQueryFn fn) {
    g_resetButtonQuery.store(fn, std::memory_order_release);
}

void setResetCode(u32 resetCode) {
    g_resetCode.store(resetCode, std::memory_order_release);
}

} // namespace rainfall::os

u32 OSGetResetCode(void) {
    return g_resetCode.load(std::memory_order_acquire);
}

BOOL OSGetResetButtonState(void) {
    rainfall::os::ResetButtonQueryFn fn = g_resetButtonQuery.load(std::memory_order_acquire);
    return (fn && fn()) ? TRUE : FALSE;
}

BOOL OSGetResetSwitchState(void) {
    return OSGetResetButtonState();
}

void OSResetSystem(int reset, u32 resetCode, BOOL forceMenu) {
    g_resetCode.store(resetCode, std::memory_order_release);
    rainfall::os::ResetSystemCallbackFn fn = g_resetSystemCallback.load(std::memory_order_acquire);
    if (fn) {
        fn(reset, resetCode, forceMenu);
    }
}

void OSSetSaveRegion(void* start, void* end) {
    std::lock_guard<std::mutex> lock(g_saveRegionMutex);
    g_saveRegionStart = start;
    g_saveRegionEnd = end;
}

void OSGetSaveRegion(void** start, void** end) {
    std::lock_guard<std::mutex> lock(g_saveRegionMutex);
    if (start) *start = g_saveRegionStart;
    if (end) *end = g_saveRegionEnd;
}

void OSAttention(const char* msg) {
    (void)msg;
}

static BOOL g_progressiveMode = FALSE;

BOOL OSGetProgressiveMode() { return g_progressiveMode; }
void OSSetProgressiveMode(BOOL mode) { g_progressiveMode = mode; }

static OSPowerCallback g_powerCallback = NULL;
OSPowerCallback OSSetPowerCallback(OSPowerCallback callback) {
    OSPowerCallback old = g_powerCallback;
    g_powerCallback = callback;
    return old;
}

void OSRegisterResetFunction(OSResetFunction* func) {}

static OSErrorHandler g_errorHandlers[16] = {0};
OSErrorHandler OSSetErrorHandler(u16 error, OSErrorHandler handler) {
    if (error >= 16) return NULL;
    OSErrorHandler old = g_errorHandlers[error];
    g_errorHandlers[error] = handler;
    return old;
}

void DCInvalidateRange(void* addr, u32 nBytes) {
    rainfall::texturecache::noteCpuWrite(addr, nBytes);
}
void DCFlushRange(void* addr, u32 nBytes) {
    rainfall::dl::cacheNoteCpuWrite(addr, nBytes);
    rainfall::texturecache::noteCpuWrite(addr, nBytes);
}
void DCFlushRangeNoSync(void* addr, u32 nBytes) {
    rainfall::dl::cacheNoteCpuWrite(addr, nBytes);
    rainfall::texturecache::noteCpuWrite(addr, nBytes);
}
void DCStoreRange(void* addr, u32 nBytes) {
    rainfall::dl::cacheNoteCpuWrite(addr, nBytes);
    rainfall::texturecache::noteCpuWrite(addr, nBytes);
}
void DCStoreRangeNoSync(void* addr, u32 nBytes) {
    rainfall::dl::cacheNoteCpuWrite(addr, nBytes);
    rainfall::texturecache::noteCpuWrite(addr, nBytes);
}
void DCTouchRange(void* addr, u32 nBytes) { (void)addr; (void)nBytes; }
void ICInvalidateRange(void* addr, u32 nBytes) {}
void LCEnable() {}
void LCDisable() {}
void PPCSync() {}

void* OSPhysicalToCached(uintptr_t addr) { return (void*)addr; }
void* OSPhysicalToUncached(uintptr_t addr) { return (void*)addr; }
uintptr_t OSCachedToPhysical(void* addr) { return (uintptr_t)addr; }
uintptr_t OSUncachedToPhysical(void* addr) { return (uintptr_t)addr; }

u32 PPCMfmsr() { return 0; }
void PPCMtmsr(u32 val) {}
u32 PPCMffpscr() { return 0; }
void PPCMtfpscr(u32 val) {}
u32 PPCMfhid0() { return 0; }
void PPCMthid0(u32 val) {}
u32 PPCMfhid2() { return 0; }
void PPCMthid2(u32 val) {}
u32 PPCMfl2cr() { return 0; }
void PPCMtl2cr(u32 val) {}

void KBInit() {}
void KBRead(void* data) {}

BOOL EXILock(s32 chan, u32 dev, void* unlockedCallback) { return TRUE; }
BOOL EXIUnlock(s32 chan) { return TRUE; }
BOOL EXISelect(s32 chan, u32 dev, u32 freq) { return TRUE; }
BOOL EXIDeselect(s32 chan) { return TRUE; }
BOOL EXIImm(s32 chan, void* buf, s32 len, u32 type, void* callback) { return TRUE; }
BOOL EXISync(s32 chan) { return TRUE; }
BOOL EXIProbe(s32 chan) { return FALSE; }

#include "dolphin/gd/GDBase.h"
#include "dolphin/gd/GDGeometry.h"

extern "C" {

ATTRIBUTE_TLS GDLObj* __GDCurrentDL = nullptr;

static GDOverflowCb s_gdOverflowCallback = nullptr;

void GDInitGDLObj(GDLObj* dl, void* start, u32 length) {
    if (!dl) return;
    dl->start = (u8*)start;
    dl->ptr = (u8*)start;
    dl->top = (u8*)start + length;
    dl->length = length;
}

void GDFlushCurrToMem() {
}

void GDPadCurr32() {
    if (__GDCurrentDL && __GDCurrentDL->ptr) {
        uintptr_t addr = (uintptr_t)__GDCurrentDL->ptr;
        uintptr_t aligned = (addr + 31) & ~31;
        while ((uintptr_t)__GDCurrentDL->ptr < aligned && __GDCurrentDL->ptr < __GDCurrentDL->top) {
            *__GDCurrentDL->ptr++ = 0;
        }
    }
}

void GDOverflowed() {
    if (s_gdOverflowCallback) {
        s_gdOverflowCallback();
    }
}

void GDSetOverflowCallback(GDOverflowCb callback) {
    s_gdOverflowCallback = callback;
}

GDOverflowCb GDGetOverflowCallback() {
    return s_gdOverflowCallback;
}

#ifdef __REVOLUTION_SDK__
void GDSetArray(GXAttr attr, const void* base_ptr, u8 stride) {
#else
void GDSetArray(GXAttr attr, void* base_ptr, u8 stride) {
#endif
    GXSetArray(attr, const_cast<void*>(base_ptr), stride);

    if (__GDCurrentDL) {
        u8 cpReg = 0xA0 + (attr - GX_VA_POS);
        u32 addr = (u32)(uintptr_t)base_ptr;
        GDWriteCPCmd(cpReg, addr);
        u8 strideReg = 0xB0 + (attr - GX_VA_POS);
        GDWriteCPCmd(strideReg, stride);
    }
}

void GDSetArrayRaw(GXAttr attr, u32 base_ptr_raw, u8 stride) {
    GXSetArray(attr, (void*)(uintptr_t)base_ptr_raw, stride);

    if (__GDCurrentDL) {
        u8 cpReg = 0xA0 + (attr - GX_VA_POS);
        GDWriteCPCmd(cpReg, base_ptr_raw);
        u8 strideReg = 0xB0 + (attr - GX_VA_POS);
        GDWriteCPCmd(strideReg, stride);
    }
}

void GDSetVtxDescv(const GXVtxDescList* attrPtr) {
    if (!attrPtr) return;

    const GXVtxDescList* origPtr = attrPtr;
    u32 vcdLo = 0;
    u32 vcdHi = 0;

    u32 rawAttr, rawType;
    memcpy(&rawAttr, &attrPtr->attr, sizeof(rawAttr));
    memcpy(&rawType, &attrPtr->type, sizeof(rawType));
    bool isBigEndian = false;

    if (rawAttr == 0xFF000000) {
        isBigEndian = true;
    } else if (rawAttr >= 0x01000000 || rawType >= 0x01000000) {
        isBigEndian = true;
    } else if (rawAttr == 0 && rawType >= 0x01000000) {
        isBigEndian = true;
    } else if (rawAttr < 0x100 && rawType < 0x100) {
        isBigEndian = false;
    } else if ((rawAttr & 0xFF) == 0 && rawAttr != 0) {
        isBigEndian = true;
    } else if ((rawType & 0xFF) == 0 && rawType != 0) {
        isBigEndian = true;
    }

    int safetyLimit = 50;

    while (safetyLimit > 0) {
        memcpy(&rawAttr, &attrPtr->attr, sizeof(rawAttr));
        memcpy(&rawType, &attrPtr->type, sizeof(rawType));

        if (isBigEndian) {
            if (rawAttr == 0xFF000000) break;
        } else {
            if (rawAttr == GX_VA_NULL) break;
        }

        const u32 attr = isBigEndian ? BSWAP32(rawAttr) : rawAttr;
        const u32 type = isBigEndian ? BSWAP32(rawType) : rawType;

        if (attr >= (u32)GX_VA_PNMTXIDX && attr <= (u32)GX_VA_TEX7MTXIDX) {
            int shift = (int)(attr - (u32)GX_VA_PNMTXIDX);
            if (type != (u32)GX_NONE) {
                vcdLo |= (1 << shift);
            }
        } else if (attr == (u32)GX_VA_POS) {
            vcdLo |= (type << 9);
        } else if (attr == (u32)GX_VA_NRM) {
            vcdLo |= (type << 11);
        } else if (attr == (u32)GX_VA_CLR0) {
            vcdLo |= (type << 13);
        } else if (attr == (u32)GX_VA_CLR1) {
            vcdLo |= (type << 15);
        } else if (attr >= (u32)GX_VA_TEX0 && attr <= (u32)GX_VA_TEX7) {
            int texIdx = (int)(attr - (u32)GX_VA_TEX0);
            vcdHi |= (type << (texIdx * 2));
        }
        attrPtr++;
        safetyLimit--;
    }

    if (__GDCurrentDL) {
        GDWriteCPCmd(0x50, vcdLo);
        GDWriteCPCmd(0x60, vcdHi);
    }

    GXClearVtxDesc();
    attrPtr = origPtr;
    safetyLimit = 50;
    while (safetyLimit > 0) {
        memcpy(&rawAttr, &attrPtr->attr, sizeof(rawAttr));
        memcpy(&rawType, &attrPtr->type, sizeof(rawType));
        if (isBigEndian) {
            if (rawAttr == 0xFF000000) break;
        } else {
            if (rawAttr == GX_VA_NULL) break;
        }
        const u32 attr = isBigEndian ? BSWAP32(rawAttr) : rawAttr;
        const u32 type = isBigEndian ? BSWAP32(rawType) : rawType;
        GXSetVtxDesc((GXAttr)attr, (GXAttrType)type);
        attrPtr++;
        safetyLimit--;
    }
}

void GDSetVtxAttrFmtv(GXVtxFmt vtxfmt, const GXVtxAttrFmtList* list) {
    if (!list || vtxfmt >= 8) return;

    const GXVtxAttrFmtList* origList = list;
    u32 rawAttr, rawCnt, rawType;
    memcpy(&rawAttr, &list->attr, sizeof(rawAttr));
    memcpy(&rawType, &list->type, sizeof(rawType));
    bool isBigEndian = false;

    if (rawAttr == 0xFF000000) {
        isBigEndian = true;
    } else if (rawAttr >= 0x01000000 || rawType >= 0x01000000) {
        isBigEndian = true;
    } else if (rawAttr < 0x100 && rawType < 0x100) {
        isBigEndian = false;
    } else if ((rawAttr & 0xFF) == 0 && rawAttr != 0) {
        isBigEndian = true;
    } else if ((rawType & 0xFF) == 0 && rawType != 0) {
        isBigEndian = true;
    }

    int safetyLimit = 50;
    while (safetyLimit > 0) {
        memcpy(&rawAttr, &list->attr, sizeof(rawAttr));
        memcpy(&rawCnt, &list->cnt, sizeof(rawCnt));
        memcpy(&rawType, &list->type, sizeof(rawType));
        if (isBigEndian) {
            if (rawAttr == 0xFF000000) break;
        } else {
            if (rawAttr == GX_VA_NULL) break;
        }

        const u32 attr = isBigEndian ? BSWAP32(rawAttr) : rawAttr;
        const u32 cnt = isBigEndian ? BSWAP32(rawCnt) : rawCnt;
        const u32 type = isBigEndian ? BSWAP32(rawType) : rawType;
        GXSetVtxAttrFmt(vtxfmt, (GXAttr)attr, (GXCompCnt)cnt, (GXCompType)type, list->frac);
        list++;
        safetyLimit--;
    }
}

}

u32 SIProbe(s32 chan) { return 0; }
u32 SIGetType(s32 chan) { return 0; }
void SIRefreshSamplingRate() {}

void OSInitStopwatch(OSStopwatch* sw, const char* name) {
    if (sw) {
        memset(sw, 0, sizeof(*sw));
        strncpy(sw->name, name ? name : "", sizeof(sw->name) - 1);
    }
}

void OSStartStopwatch(OSStopwatch* sw) {
    if (sw) sw->running = TRUE;
}

void OSStopStopwatch(OSStopwatch* sw) {
    if (sw) sw->running = FALSE;
}

void OSResetStopwatch(OSStopwatch* sw) {
    if (sw) {
        sw->total = 0;
        sw->hits = 0;
        sw->min = 0;
        sw->max = 0;
    }
}

OSTime OSCheckStopwatch(OSStopwatch* sw) {
    return sw ? sw->total : 0;
}

void OSDumpStopwatch(OSStopwatch* sw) {
    (void)sw;
}

void C_MTXLightPerspective(Mtx m, f32 fovY, f32 aspect, f32 scaleS, f32 scaleT, f32 transS, f32 transT) {
    f32 angle = fovY * 0.5f * 3.14159265f / 180.0f;
    f32 cot = cosf(angle) / sinf(angle);

    memset(m, 0, sizeof(Mtx));
    m[0][0] = (cot / aspect) * scaleS;
    m[0][2] = -transS;
    m[1][1] = cot * scaleT;
    m[1][2] = -transT;
    m[2][2] = -1.0f;
}

void C_MTXLightOrtho(Mtx m, f32 t, f32 b, f32 l, f32 r, f32 scaleS, f32 scaleT, f32 transS, f32 transT) {
    memset(m, 0, sizeof(Mtx));
    m[0][0] = (2.0f / (r - l)) * scaleS;
    m[0][3] = (-(r + l) / (r - l)) * scaleS + transS;
    m[1][1] = (2.0f / (t - b)) * scaleT;
    m[1][3] = (-(t + b) / (t - b)) * scaleT + transT;
    m[2][2] = 0.0f;
    m[2][3] = 1.0f;
}

void C_MTXLightFrustum(Mtx m, f32 t, f32 b, f32 l, f32 r, f32 n, f32 scaleS, f32 scaleT, f32 transS, f32 transT) {
    memset(m, 0, sizeof(Mtx));
    m[0][0] = ((2.0f * n) / (r - l)) * scaleS;
    m[0][2] = ((r + l) / (r - l)) * scaleS - transS;
    m[1][1] = ((2.0f * n) / (t - b)) * scaleT;
    m[1][2] = ((t + b) / (t - b)) * scaleT - transT;
    m[2][2] = -1.0f;
}

// demo

void DEMOInit(struct _GXRenderModeObj *mode) {}
void DEMOUpdateStats(unsigned char inc) {}
void DEMOPrintStats(void) {}

void PPCHalt() {
    DEBUG_TRAP();
    abort();
}
