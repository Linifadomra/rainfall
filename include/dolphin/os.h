/**
 * pc/include/dolphin/os.h
 *
 * PC replacement for GameCube/Wii OS functions.
 * This file serves as the main OS header and guards against
 * the original game headers.
 */

#ifndef PC_DOLPHIN_OS_H
#define PC_DOLPHIN_OS_H

// Also define the original guard to prevent double inclusion
#ifndef _DOLPHIN_OS_H_
#define _DOLPHIN_OS_H_
#endif

#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

// =============================================================================
// FORWARD DECLARATIONS
// =============================================================================

struct OSContext;
struct OSAlarm;
struct OSModuleHeader;
typedef struct OSModuleHeader OSModuleHeader;

// =============================================================================
// FONT
// =============================================================================

typedef struct OSFontHeader {
    u16 type;
    u16 firstChar;
    u16 lastChar;
    u16 invalChar;
    u16 ascent;
    u16 descent;
    u16 width;
    u16 leading;
    u16 cellWidth;
    u16 cellHeight;
    u32 sheetSize;
    u16 sheetFormat;
    u16 sheetRow;
    u16 sheetColumn;
    u16 sheetWidth;
    u16 sheetHeight;
    u16 widthTableOffset;
    u32 sheetImageOffset;
    u32 sheetFullSize;
} OSFontHeader;

void* OSGetFontEncode(void);

// =============================================================================
// INITIALIZATION
// =============================================================================

void OSInit(void);

// =============================================================================
// INTERRUPTS
// =============================================================================

BOOL OSDisableInterrupts(void);
BOOL OSEnableInterrupts(void);
BOOL OSRestoreInterrupts(BOOL enable);
BOOL PC_BeginInterruptCallback(void);
void PC_EndInterruptCallback(void);

// =============================================================================
// Dolphin OS
// =============================================================================

#include "dolphin/os/OSThread.h"
#include "dolphin/os/OSMessage.h"
#include "dolphin/os/OSException.h"
#include "dolphin/os/OSReset.h"
#include "dolphin/os/OSResetSW.h"
#include "dolphin/os/OSExpansion.h"
#include "dolphin/os/OSInterrupt.h"
#include "dolphin/os/OSTime.h"
#include "dolphin/os/OSBootInfo.h"
#include "dolphin/os/OSAlloc.h"
#include "dolphin/os/OSArena.h"
#include "dolphin/os/OSUtil.h"
#include "dolphin/os/OSModule.h"
#include "dolphin/os/OSCache.h"
#include "dolphin/os/OSPriv.h"
#include "dolphin/os/OSMemory.h"

// =============================================================================
// CONSOLE OUTPUT
// =============================================================================

// PC PORT: OS_REPORT is noisy. Set to 1 to enable
#ifndef PC_ENABLE_OS_REPORT
#define PC_ENABLE_OS_REPORT 1
#endif

#if PC_ENABLE_OS_REPORT
#define OSReport printf
#define OSReport_Error printf
#define OSReport_Warning printf
#define OSReport_System printf
#define OSVReport vprintf
#else
#define OSReport(...)
#define OSReport_Error(...)
#define OSReport_Warning(...)
#define OSReport_System(...)
#define OSVReport(...)
#endif

#if DEBUG
#define OS_REPORT printf
#define OS_WARNING(...) printf(__VA_ARGS__)
#define OS_REPORT_ERROR(...) printf(__VA_ARGS__)
#define OS_PANIC(line, msg) OSPanic(__FILE__, line, msg)
#else
#define OS_REPORT(...)
#define OS_WARNING(...)
#define OS_REPORT_ERROR(...)
#define OS_PANIC(line, msg) ((void)0)
#endif

void OSReportInit(void);
void OSReportEnable(void);
void OSReportDisable(void);
void OSPanic(const char* file, int line, const char* msg, ...);
void OSReport_FatalError(const char* msg, ...);
void OSRegisterVersion(const char*);

// =============================================================================
// ALARM
// =============================================================================

typedef void (*OSAlarmHandler)(struct OSAlarm* alarm, struct OSContext* context);

typedef struct OSAlarm {
    OSAlarmHandler handler;
    u32 tag;
    OSTime fire;
    struct OSAlarm* prev;
    struct OSAlarm* next;
    OSTime period;
    OSTime start;
    void* userData;
} OSAlarm;

BOOL OSCheckAlarmQueue(void);
void OSInitAlarm(void);
void OSCreateAlarm(OSAlarm* alarm);
void OSSetAlarm(OSAlarm* alarm, OSTime tick, OSAlarmHandler handler);
void OSSetAbsAlarm(OSAlarm* alarm, OSTime time, OSAlarmHandler handler);
void OSSetPeriodicAlarm(OSAlarm* alarm, OSTime start, OSTime period, OSAlarmHandler handler);
void OSCancelAlarm(OSAlarm* alarm);
void OSSetAlarmTag(OSAlarm* alarm, u32 tag);
void OSCancelAlarms(u32 tag);
void OSSetAlarmUserData(OSAlarm* alarm, void* userData);
void* OSGetAlarmUserData(const OSAlarm* alarm);

// =============================================================================
// STOPWATCH (Profiling)
// =============================================================================

typedef struct OSStopwatch {
    char name[32];
    OSTime total;
    u32 hits;
    OSTime min;
    OSTime max;
    OSTime last;
    BOOL running;
} OSStopwatch;

void OSInitStopwatch(OSStopwatch* sw, const char* name);
void OSStartStopwatch(OSStopwatch* sw);
void OSStopStopwatch(OSStopwatch* sw);
void OSResetStopwatch(OSStopwatch* sw);
OSTime OSCheckStopwatch(OSStopwatch* sw);
void OSDumpStopwatch(OSStopwatch* sw);

// =============================================================================
// CONSOLE/RESET
// =============================================================================

#define OS_CONSOLE_MASK 0xf0000000
#define OS_CONSOLE_RETAIL 0x00000000
#define OS_CONSOLE_DEVELOPMENT 0x10000000
#define OS_CONSOLE_TDEV 0x20000000

#define OS_CONSOLE_RETAIL4 0x00000004
#define OS_CONSOLE_RETAIL3 0x00000003
#define OS_CONSOLE_RETAIL2 0x00000002
#define OS_CONSOLE_RETAIL1 0x00000001
#define OS_CONSOLE_TDEVHW4 0x20000007
#define OS_CONSOLE_TDEVHW3 0x20000006
#define OS_CONSOLE_TDEVHW2 0x20000005
#define OS_CONSOLE_TDEVHW1 0x20000004
#define OS_CONSOLE_DEVHW4 0x10000007
#define OS_CONSOLE_DEVHW3 0x10000006
#define OS_CONSOLE_DEVHW2 0x10000005
#define OS_CONSOLE_DEVHW1 0x10000004
#define OS_CONSOLE_MINNOW 0x10000003
#define OS_CONSOLE_ARTHUR 0x10000002
#define OS_CONSOLE_PC_EMULATOR 0x10000001
#define OS_CONSOLE_EMULATOR 0x10000000

u32 OSGetConsoleType(void);
u32 OSGetResetCode(void);
BOOL OSGetResetSwitchState(void);

// Reset functions
void OSResetSystem(int reset, u32 resetCode, BOOL forceMenu);
void OSSetSaveRegion(void* start, void* end);
void OSAttention(const char* msg);
void OSRestart(int val);
void OSReturnToMenu(void);
void OSRebootSystem(void);
void OSShutdownSystem(void);

// Progressive mode
#define OS_PROGRESSIVE_MODE_OFF 0
#define OS_PROGRESSIVE_MODE_ON  1
#define OS_EURGB60_OFF          0
#define OS_EURGB60_ON           1

BOOL OSGetProgressiveMode(void);
void OSSetProgressiveMode(BOOL mode);

#define OS_SOUND_MODE_MONO    0
#define OS_SOUND_MODE_STEREO  1
#define OS_SOUND_MODE_SURROUND 2

u32 OSGetSoundMode(void);
void OSSetSoundMode(u32 mode);

// Power callbacks
typedef void (*OSPowerCallback)(void);
OSPowerCallback OSSetPowerCallback(OSPowerCallback callback);

// State save
void OSGetSaveRegion(void** start, void** end);

// =============================================================================
// CACHE
// =============================================================================

void OSInitFastCast(void);
void LCEnable(void);
void LCDisable(void);
void PPCSync(void);

// =============================================================================
// PPC ARCHITECTURE
// =============================================================================

u32 PPCMfmsr(void);
void PPCMtmsr(u32 val);
u32 PPCMffpscr(void);
void PPCMtfpscr(u32 val);
u32 PPCMfhid0(void);
void PPCMthid0(u32 val);
u32 PPCMfhid2(void);
void PPCMthid2(u32 val);
u32 PPCMfl2cr(void);
void PPCMtl2cr(u32 val);

// =============================================================================
// FLOAT CONVERSION
// =============================================================================

static inline s16 __OSf32tos16(f32 inF) {
    s16 result;
    if (inF != inF) {
        result = 0;
    } else if (inF >= 32767.0f) {
        result = 32767;
    } else if (inF <= -32768.0f) {
        result = -32768;
    } else {
        result = (s16)inF;
    }
    return result;
}

static inline void OSf32tos16(const f32* f, s16* out) {
    *out = __OSf32tos16(*f);
}

static inline u8 __OSf32tou8(f32 inF) {
    u8 result;
    if (inF >= 255.0f) {
        result = 255;
    } else if (inF <= 0.0f) {
        result = 0;
    } else {
        result = (u8)inF;
    }
    return result;
}

static inline void OSf32tou8(const f32* f, u8* out) {
    *out = __OSf32tou8(*f);
}

static inline f32 __OSs8tof32(s8 in) {
    return (f32)in;
}

static inline void OSs8tof32(const s8* in, f32* out) {
    *out = __OSs8tof32(*in);
}

static inline f32 __OSu8tof32(u8 in) {
    return (f32)in;
}

static inline void OSu8tof32(const u8* in, f32* out) {
    *out = __OSu8tof32(*in);
}

static inline f32 __OSs16tof32(s16 in) {
    return (f32)in;
}

static inline void OSs16tof32(const s16* in, f32* out) {
    *out = __OSs16tof32(*in);
}

static inline f32 __OSu16tof32(u16 in) {
    return (f32)in;
}

static inline void OSu16tof32(const u16* in, f32* out) {
    *out = __OSu16tof32(*in);
}

static inline s8 __OSf32tos8(f32 inF) {
    s8 result;
    if (inF >= 127.0f) {
        result = 127;
    } else if (inF <= -128.0f) {
        result = -128;
    } else {
        result = (s8)inF;
    }
    return result;
}

static inline void OSf32tos8(const f32* in, s8* out) {
    *out = __OSf32tos8(*in);
}

static inline u16 __OSf32tou16(f32 inF) {
    u16 result;
    if (inF >= 65535.0f) {
        result = 65535;
    } else if (inF <= 0.0f) {
        result = 0;
    } else {
        result = (u16)inF;
    }
    return result;
}

static inline void OSf32tou16(const f32* f, u16* out) {
    *out = __OSf32tou16(*f);
}

// =============================================================================
// ASSERTIONS
// =============================================================================

#define OSHalt(msg) do { printf("HALT: %s\n", msg); while(1); } while(0)
#define OSAssert(file, line, exp, ...) ((void)0)
#define OSAssertMessage(file, line, exp, ...) ((void)0)

// =============================================================================
// OS definition stubs
// =============================================================================

#define __OSPhysicalMemSize        0
#define __OSTVMode                 0
#define __OSActiveThreadQueue      0
#define __OSCurrentThread          0
#define __OSSimulatedMemSize       0
#define __OSBusClock               0
#define __OSCoreClock              0
#define __OSDeviceCode             0
#define __OSLockedFlag             0
#define __OSWirelessPadFixMode     0
#define __OSLaunchPartitionType    0
#define __OSDeviceCheckCode        0

extern u8 __OSReport_disable;
extern u8 __OSReport_Error_disable;
extern u8 __OSReport_Warning_disable;
extern u8 __OSReport_System_disable;
extern u8 __OSReport_enable;

// =============================================================================
// Language
// =============================================================================

#define OS_LANGUAGE_ENGLISH 0
#define OS_LANGUAGE_GERMAN  1
#define OS_LANGUAGE_FRENCH  2
#define OS_LANGUAGE_SPANISH 3
#define OS_LANGUAGE_ITALIAN 4
#define OS_LANGUAGE_DUTCH   5

u8 OSGetLanguage(void);
void OSSetLanguage(u8 language);
void OSSetEuRgb60Mode(u32 mode);
u32 OSGetEuRgb60Mode(void);

#ifdef __cplusplus
}
#endif

#endif // PC_DOLPHIN_OS_H
