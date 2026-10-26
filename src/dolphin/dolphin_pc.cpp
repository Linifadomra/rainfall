#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdarg.h>
#include <atomic>
#include <stdint.h>
#include <array>

#ifdef __SWITCH__
#include <switch.h>
#endif

#ifdef __vita__
#include <vitasdk.h>
#endif

#ifdef _WIN32
#include "rainfall/utility/pc_windows.h"
#else
#include <unistd.h>
#include <pthread.h>
#include <sched.h>
#endif

#include "dolphin/os.h"
#include "dolphin/base/PPCArch.h"
#include <rainfall/dbg.h>
#include "rainfall/heap_diag.h"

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

#include "os/__os.hpp"

static std::atomic<BOOL> g_interruptsEnabled{TRUE};
static std::atomic<u32> g_interruptCallbackDepth{0};
static std::atomic<uintptr_t> g_interruptCallbackOwner{0};

static uintptr_t PC_GetCurrentInterruptThreadToken() {
#ifdef _WIN32
    return (uintptr_t)GetCurrentThreadId();
#elif defined(__SWITCH__)
    return (uintptr_t)armGetTls();
#else
    return (uintptr_t)pthread_self();
#endif
}

static bool PC_IsCurrentInterruptCallbackThread() {
    const uintptr_t owner = g_interruptCallbackOwner.load(std::memory_order_acquire);
    return owner != 0 && owner == PC_GetCurrentInterruptThreadToken();
}

static void PC_WaitForInterruptCallbackIdle() {
    while (!PC_IsCurrentInterruptCallbackThread() &&
           g_interruptCallbackDepth.load(std::memory_order_acquire) != 0) {
#ifdef __SWITCH__
        svcSleepThread(1000);
#elif defined(_WIN32)
        Sleep(0);
#elif defined(__vita__)
    sceKernelDelayThreadCB(1000);
#else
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

void OSTicksToCalendarTime(OSTime ticks, OSCalendarTime* cal) {
    memset(cal, 0, sizeof(OSCalendarTime));

    if (ticks < 0) {
        ticks = 0;
    }

    // Compatibility: old PC saves stored OSGetTime() from a monotonic clock.
    // Those values look like 1970 dates if interpreted directly as epoch ticks.
    const OSTime kEpoch2000Ticks = 946684800LL * 40500000LL;  // 2000-01-01
    OSTime wallTicks = ticks;
    if (wallTicks > 0 && wallTicks < kEpoch2000Ticks) {
        wallTicks += getEpochOffset_PC();
        if (wallTicks < 0) {
            wallTicks = 0;
        }
    }

    time_t when = (time_t)(wallTicks / 40500000LL);
    struct tm* t = localtime(&when);
    if (t) {
        cal->sec = t->tm_sec;
        cal->min = t->tm_min;
        cal->hour = t->tm_hour;
        cal->mday = t->tm_mday;
        cal->mon = t->tm_mon;
        cal->year = t->tm_year + 1900;
        cal->wday = t->tm_wday;
        cal->yday = t->tm_yday;
        cal->msec = 0;
        cal->usec = 0;
    }
}

// TODO: move to OSArena.c

#if defined(__vita__) || defined(__3DS__)
static constexpr std::size_t kN3dsArenaSize = 48 * 1024 * 1024;
static std::byte* const s_n3dsArena = static_cast<std::byte*>(::malloc(kN3dsArenaSize));
static void* s_arenaLo = s_n3dsArena;
static void* s_arenaHi = s_n3dsArena + kN3dsArenaSize;
#else
static std::array<std::byte, 256 * 1024 * 1024> s_arena;
static void* s_arenaLo = s_arena.data();
static void* s_arenaHi = s_arena.data() + s_arena.size();
#endif

void* OSGetMEM1ArenaLo() { return s_arenaLo; }
void* OSGetMEM1ArenaHi() { return s_arenaHi; }

void* OSGetArenaLo() { return s_arenaLo; }
void* OSGetArenaHi() { return s_arenaHi; }

void OSSetMEM1ArenaLo(void* addr) { s_arenaLo = addr; }
void OSSetMEM1ArenaHi(void* addr) { s_arenaHi = addr; }

void OSSetArenaLo(void* addr) { s_arenaLo = addr; }
void OSSetArenaHi(void* addr) { s_arenaHi = addr; }

static std::array<std::byte, 64 * 1024 * 1024> s_arena2;

static void* s_arena2Lo = s_arena2.data();
static void* s_arena2Hi = s_arena2.data() + s_arena2.size();

void* OSGetMEM2ArenaLo() { return s_arena2Lo; }
void* OSGetMEM2ArenaHi() { return s_arena2Hi; }

void OSSetMEM2ArenaLo(void* addr) { s_arena2Lo = addr; }
void OSSetMEM2ArenaHi(void* addr) { s_arena2Hi = addr; }

// TODO: move to OSInterrupt.c

BOOL OSDisableInterrupts() {
    BOOL old = g_interruptsEnabled.exchange(FALSE, std::memory_order_acq_rel);
    PC_WaitForInterruptCallbackIdle();
    return old;
}

BOOL OSEnableInterrupts() {
    return g_interruptsEnabled.exchange(TRUE, std::memory_order_acq_rel);
}

BOOL OSRestoreInterrupts(BOOL enable) {
    BOOL old = g_interruptsEnabled.exchange(enable, std::memory_order_acq_rel);
    if (!enable) {
        PC_WaitForInterruptCallbackIdle();
    }
    return old;
}

extern "C" BOOL PC_BeginInterruptCallback() {
    if (!g_interruptsEnabled.load(std::memory_order_acquire)) {
        return FALSE;
    }

    const uintptr_t threadToken = PC_GetCurrentInterruptThreadToken();
    g_interruptCallbackDepth.fetch_add(1, std::memory_order_acq_rel);
    if (!g_interruptsEnabled.load(std::memory_order_acquire)) {
        g_interruptCallbackDepth.fetch_sub(1, std::memory_order_acq_rel);
        return FALSE;
    }

    g_interruptCallbackOwner.store(threadToken, std::memory_order_release);
    return TRUE;
}

extern "C" void PC_EndInterruptCallback() {
    const u32 oldDepth = g_interruptCallbackDepth.fetch_sub(1, std::memory_order_acq_rel);
    if (oldDepth <= 1) {
        g_interruptCallbackOwner.store(0, std::memory_order_release);
    }
}

extern "C" BOOL PC_AreInterruptsEnabled() {
    return g_interruptsEnabled.load(std::memory_order_acquire);
}

BOOL OSGetResetButtonState(void) {
    return FALSE;
}

int OSGetResetSwitchState(void) {
    return OSGetResetButtonState();
}

void OSResetSystem(int reset, u32 resetCode, BOOL forceMenu) {
    (void)reset; (void)resetCode; (void)forceMenu;
}

void OSSetSaveRegion(void* start, void* end) {
}

void OSGetSaveRegion(void** start, void** end) {
    if (start) *start = NULL;
    if (end) *end = NULL;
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

void DCInvalidateRange(void* addr, u32 nBytes) {}
void DCFlushRange(void* addr, u32 nBytes) { rfDLCacheNoteCpuWrite(addr, nBytes); }
void DCFlushRangeNoSync(void* addr, u32 nBytes) { rfDLCacheNoteCpuWrite(addr, nBytes); }
void DCStoreRange(void* addr, u32 nBytes) { rfDLCacheNoteCpuWrite(addr, nBytes); }
void DCStoreRangeNoSync(void* addr, u32 nBytes) { rfDLCacheNoteCpuWrite(addr, nBytes); }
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

BOOL OSCheckAlarmQueue() { return FALSE; }
void OSInitAlarm() {}
void OSCreateAlarm(OSAlarm* alarm) {
    if (alarm) {
        memset(alarm, 0, sizeof(OSAlarm));
    }
}

void OSSetAlarm(OSAlarm* alarm, OSTime tick, OSAlarmHandler handler) {
    if (alarm) {
        alarm->handler = handler;
        alarm->fire = OSGetTime() + tick;
    }
}

void OSSetAbsAlarm(OSAlarm* alarm, OSTime time, OSAlarmHandler handler) {
    if (alarm) {
        alarm->handler = handler;
        alarm->fire = time;
    }
}

void OSSetPeriodicAlarm(OSAlarm* alarm, OSTime start, OSTime period, OSAlarmHandler handler) {
    if (alarm) {
        alarm->handler = handler;
        alarm->start = start;
        alarm->period = period;
        alarm->fire = start;
    }
}

void OSCancelAlarm(OSAlarm* alarm) {
    if (alarm) {
        alarm->handler = NULL;
    }
}

void OSSetAlarmTag(OSAlarm* alarm, u32 tag) {
    if (alarm) {
        alarm->tag = tag;
    }
}

void OSCancelAlarms(u32 tag) {
}

void OSSetAlarmUserData(OSAlarm* alarm, void* userData) {
    if (alarm) {
        alarm->userData = userData;
    }
}

void* OSGetAlarmUserData(const OSAlarm* alarm) {
    return alarm ? alarm->userData : nullptr;
}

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
