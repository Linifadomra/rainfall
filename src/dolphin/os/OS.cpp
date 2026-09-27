#include "__os.hpp"

#include <mutex>
#include "rainfall/render/rf_host_alloc.h"
#include "dolphin/gx/GXEnum.h"
#include "dolphin/os/OSTime.h"
#include <dolphin/dolphin.h>
#include <dolphin/os.h>
#include <dolphin/db.h>
#include <string.h>
#include <dolphin/hw_regs.h>

u8 __OSReport_disable         = 0;
u8 __OSReport_Error_disable   = 0;
u8 __OSReport_Warning_disable = 0;
u8 __OSReport_System_disable  = 0;
u8 __OSReport_enable          = 0;

// taken from decomp

#define NOP 0x60000000

// external functions
extern void EnableMetroTRKInterrupts(void);
extern void __OSInitMemoryProtection(void);

#define DB_EXCEPTIONRET_OFFSET 0xC
#define DB_EXCEPTIONDEST_OFFSET 0x8
#define OS_CURRENTCONTEXT_PADDR 0x00C0
#define OS_EXCEPTIONTABLE_ADDR 0x3000
#define OS_DBJUMPPOINT_ADDR 0x60

#if SDK_REVISION < 1
#define BUILD_DATE  "Apr  5 2004"
#define DBUILD_TIME "03:55:13"
#define RBUILD_TIME "04:13:58"
#elif SDK_REVISION < 2
#define BUILD_DATE  "May 21 2004"
#define DBUILD_TIME "09:15:32"
#define RBUILD_TIME "09:28:09"
#else
#define BUILD_DATE  "Nov 10 2004"
#define DBUILD_TIME "06:08:19"
#define RBUILD_TIME "06:26:41"
#endif

#if DEBUG
const char* __OSVersion = "<< Dolphin SDK - OS\tdebug build: " BUILD_DATE " " DBUILD_TIME " (0x2301) >>";
#else
const char* __OSVersion = "<< Dolphin SDK - OS\trelease build: " BUILD_DATE " " RBUILD_TIME " (0x2301) >>";
#endif

static DVDDriveInfo DriveInfo;
static DVDCommandBlock DriveBlock;
OSExecParams __OSRebootParams;

extern u32 __DVDLongFileNameFlag;
extern u32 __PADSpec;

// defined in link script
extern u8 __ArenaLo[];
extern char _stack_addr[];
extern u8 __ArenaHi[];

static OSBootInfo* BootInfo;
static u32* BI2DebugFlag;
static u32 BI2DebugFlagHolder;

OSTime __OSStartTime;
BOOL __OSInIPL;
void (**OSExceptionTable)(u8, OSContext*);
BOOL AreWeInitialized;
f32 ZeroPS[2];
f64 ZeroF;

// prototypes
static void __OSInitFPRs(void);
static void OSExceptionInit(void);

// dummy entry points to the OS Exception vector
void __OSEVStart(void);
void __OSEVEnd(void);
void __OSEVSetNumber(void);
void __OSExceptionVector(void);
void __DBVECTOR(void);
void __OSDBINTSTART(void);
void __OSDBINTEND(void);
void __OSDBJUMPSTART(void);
void __OSDBJUMPEND(void);

u32 __OSIsDebuggerPresent(void) {
    return *(u32*)OSPhysicalToCached(0x40);
}

/* clang-format off */
#ifdef __GEKKO__
asm void __OSFPRInit(void) {
    // clang-format off
    nofralloc

    mfmsr r3
    ori r3, r3, 0x2000
    mtmsr r3

    mfspr r3, 0x398
    rlwinm. r3, r3, 3, 0x1f, 0x1f
    beq skip_ps_init

    lis r3, ZeroPS@ha
    addi r3, r3, ZeroPS@l
    psq_l f0, 0(r3), 0, 0
    ps_mr f1, f0
    ps_mr f2, f0
    ps_mr f3, f0
    ps_mr f4, f0
    ps_mr f5, f0
    ps_mr f6, f0
    ps_mr f7, f0
    ps_mr f8, f0
    ps_mr f9, f0
    ps_mr f10, f0
    ps_mr f11, f0
    ps_mr f12, f0
    ps_mr f13, f0
    ps_mr f14, f0
    ps_mr f15, f0
    ps_mr f16, f0
    ps_mr f17, f0
    ps_mr f18, f0
    ps_mr f19, f0
    ps_mr f20, f0
    ps_mr f21, f0
    ps_mr f22, f0
    ps_mr f23, f0
    ps_mr f24, f0
    ps_mr f25, f0
    ps_mr f26, f0
    ps_mr f27, f0
    ps_mr f28, f0
    ps_mr f29, f0
    ps_mr f30, f0
    ps_mr f31, f0

skip_ps_init:
    lfd f0, ZeroF(r13)
    fmr f1, f0
    fmr f2, f0
    fmr f3, f0
    fmr f4, f0
    fmr f5, f0
    fmr f6, f0
    fmr f7, f0
    fmr f8, f0
    fmr f9, f0
    fmr f10, f0
    fmr f11, f0
    fmr f12, f0
    fmr f13, f0
    fmr f14, f0
    fmr f15, f0
    fmr f16, f0
    fmr f17, f0
    fmr f18, f0
    fmr f19, f0
    fmr f20, f0
    fmr f21, f0
    fmr f22, f0
    fmr f23, f0
    fmr f24, f0
    fmr f25, f0
    fmr f26, f0
    fmr f27, f0
    fmr f28, f0
    fmr f29, f0
    fmr f30, f0
    fmr f31, f0

    mtfsf 0xff, f0
    blr
    // clang-format on
}
#endif

static void DisableWriteGatherPipe(void) {
    u32 hid2;

    hid2 = PPCMfhid2();
    hid2 &= ~0x40000000;
    PPCMthid2(hid2);
}

u32 OSGetConsoleType() { return OS_CONSOLE_DEVELOPMENT; }

// needed for assert
#undef NULL
#define NULL 0

static void ClearArena(void) {
    if (!((OSGetResetCode() & 0x80000000) ? TRUE : FALSE)) {
        memset(OSGetArenaLo(), 0, (uintptr_t)OSGetArenaHi() - (uintptr_t)OSGetArenaLo());
        return;
    }

    if (__OSRebootParams.regionStart == NULL) {
        memset(OSGetArenaLo(), 0, (uintptr_t)OSGetArenaHi() - (uintptr_t)OSGetArenaLo());
        return;
    }

    ASSERTLINE(683, __OSRebootParams.regionEnd != NULL);

    if ((uintptr_t)OSGetArenaLo() < (uintptr_t)__OSRebootParams.regionStart) {
        if ((uintptr_t)OSGetArenaHi() <= (uintptr_t)__OSRebootParams.regionStart) {
            memset(OSGetArenaLo(), 0, (uintptr_t)OSGetArenaHi() - (uintptr_t)OSGetArenaLo());
            return;
        }

        memset(OSGetArenaLo(), 0, (uintptr_t)__OSRebootParams.regionStart - (uintptr_t)OSGetArenaLo());

        if ((uintptr_t)OSGetArenaHi() > (uintptr_t)__OSRebootParams.regionEnd) {
            memset(__OSRebootParams.regionEnd, 0, (uintptr_t)OSGetArenaHi() - (uintptr_t)__OSRebootParams.regionEnd);
        }
    }
}

static void InquiryCallback(s32, DVDCommandBlock* block) {}

static u32 __OSExceptionLocations[] = {
    0x00000100, 0x00000200, 0x00000300, 0x00000400, 0x00000500, 0x00000600, 0x00000700, 0x00000800,
    0x00000900, 0x00000C00, 0x00000D00, 0x00000F00, 0x00001300, 0x00001400, 0x00001700,
};

static void OSExceptionInit(void) {
    /*__OSException exception;
    void* destAddr;
    
    // These two vars help us change the exception number embedded
    // in the exception handler code.
    u32* opCodeAddr;
    u32 oldOpCode;
    
    // Address range of the actual code to be copied.
    u8* handlerStart;
    u32 handlerSize;
    
    ASSERTMSGLINE(1063, ((u32)&__OSEVEnd - (u32)&__OSEVStart) <= 0x100, "OSExceptionInit(): too big exception vector code.");
      
    // Install the first level exception vector.
    opCodeAddr = (u32*)__OSEVSetNumber;
    oldOpCode = *opCodeAddr;
    handlerStart = (u8*)__OSEVStart;
    handlerSize = (u32)((u8*)__OSEVEnd - (u8*)__OSEVStart);
    
    // Install the DB integrator, only if we are the first OSInit to be run
    destAddr = (void*)OSPhysicalToCached(OS_DBJUMPPOINT_ADDR);
    if (*(u32*)destAddr == 0) // Lomem should be zero cleared only once by BS2
    {
        DBPrintf("Installing OSDBIntegrator\n");
        memcpy(destAddr, (void*)__OSDBINTSTART, (u32)__OSDBINTEND - (u32)__OSDBINTSTART);
        DCFlushRangeNoSync(destAddr, (u32)__OSDBINTEND - (u32)__OSDBINTSTART);
        __sync();
        ICInvalidateRange(destAddr, (u32)__OSDBINTEND - (u32)__OSDBINTSTART);
    }
    
    // Copy the right vector into the table
    for (exception = 0; exception < __OS_EXCEPTION_MAX; exception++) {
        if (BI2DebugFlag && (*BI2DebugFlag >= 2) && __DBIsExceptionMarked(exception)) {
            // this DBPrintf is suspicious.
            DBPrintf(">>> OSINIT: exception %d commandeered by TRK\n", exception);
            continue;
        }
        
        // Modify the copy of code in text before transferring
        // to the exception table.
        *opCodeAddr = oldOpCode | exception;
        
        // Modify opcodes at __DBVECTOR if necessary
        if (__DBIsExceptionMarked(exception)) {
            DBPrintf(">>> OSINIT: exception %d vectored to debugger\n", exception);
            memcpy((void*)__DBVECTOR, (void*)__OSDBJUMPSTART, (u32)__OSDBJUMPEND - (u32)__OSDBJUMPSTART);
        } else {
            // make sure the opcodes are still nop
            u32* ops = (u32*)__DBVECTOR;
            int cb;
            
            for (cb = 0; cb < (u32)__OSDBJUMPEND - (u32)__OSDBJUMPSTART; cb += sizeof(u32)) {
                *ops++ = NOP;
            }
        }
        
        // Install the modified handler.
        destAddr = (void*)OSPhysicalToCached(__OSExceptionLocations[(u32)exception]);
        memcpy(destAddr, handlerStart, handlerSize);
        DCFlushRangeNoSync(destAddr, handlerSize);
        __sync();
        ICInvalidateRange(destAddr, handlerSize);
    }
    // initialize pointer to exception table
    OSExceptionTable = (void*)OSPhysicalToCached(OS_EXCEPTIONTABLE_ADDR);
    
    // install default exception handlers
    for (exception = 0; exception < __OS_EXCEPTION_MAX; exception++) {
        __OSSetExceptionHandler(exception, OSDefaultExceptionHandler);
    }
    
    // restore the old opcode, so that we can re-start an application without
    // downloading the text segments
    *opCodeAddr = oldOpCode;
    
    DBPrintf("Exceptions initialized...\n");*/
}

__OSExceptionHandler __OSSetExceptionHandler(__OSException exception, __OSExceptionHandler handler) {
    __OSExceptionHandler oldHandler;
    
    ASSERTMSGLINE(1205, exception < __OS_EXCEPTION_MAX, "__OSSetExceptionHandler(): unknown exception."); 
    
    oldHandler = OSExceptionTable[exception];
    OSExceptionTable[exception] = handler;
    return oldHandler;
}

__OSExceptionHandler __OSGetExceptionHandler(__OSException exception) {
    ASSERTMSGLINE(1228, exception < __OS_EXCEPTION_MAX, "__OSGetExceptionHandler(): unknown exception.");
    return OSExceptionTable[exception];
}

void __OSUnhandledException(__OSException exception, OSContext* context, u32 dsisr, u32 dar);

u32 __OSGetDIConfig(void) {
    return (__DIRegs[9] & 0xFF);
}

void OSRegisterVersion(const char* id) {
    OSReport("%s\n", id);
}

// pc reimplementations

#if defined(__APPLE__)
#include <mach/mach_time.h>
#include <sys/time.h>

static uint64_t s_machBaseTime = 0;
static uint64_t s_machBaseTicks = 0;
static mach_timebase_info_data_t s_timebaseInfo = {0, 0};

static inline void initClockPlatform() {
    if (s_timebaseInfo.denom == 0) {
        mach_timebase_info(&s_timebaseInfo);
        struct timeval tv;
        gettimeofday(&tv, nullptr);
        s_machBaseTime = mach_absolute_time();
        s_machBaseTicks = (uint64_t)tv.tv_sec * 40500000ULL + ((uint64_t)tv.tv_usec * 40500000ULL) / 1000000ULL;
    }
}

OSTime wallClockTicks_PC() {
    initClockPlatform();
    uint64_t elapsedMach = mach_absolute_time() - s_machBaseTime;
    // elapsedNs = elapsedMach * s_timebaseInfo.numer / s_timebaseInfo.denom
    // elapsedTicks = elapsedNs * 40500000 / 1000000000 = elapsedNs * 81 / 2000
    uint64_t elapsedNs = (elapsedMach * s_timebaseInfo.numer) / s_timebaseInfo.denom;
    uint64_t elapsedTicks = (elapsedNs * 81ULL) / 2000ULL;
    return (OSTime)(s_machBaseTicks + elapsedTicks);
}

OSTime monotonicTicks_PC() {
    initClockPlatform();
    uint64_t mach = mach_absolute_time();
    uint64_t ns = (mach * s_timebaseInfo.numer) / s_timebaseInfo.denom;
    return (OSTime)((ns * 81ULL) / 2000ULL);
}

#elif defined(_WIN32)
#include <windows.h>

static LARGE_INTEGER s_qpcFreq = {0};
static uint64_t s_qpcBase = 0;
static uint64_t s_winBaseTicks = 0;

static inline void initClockPlatform() {
    if (s_qpcFreq.QuadPart == 0) {
        QueryPerformanceFrequency(&s_qpcFreq);
        FILETIME ft;
        GetSystemTimeAsFileTime(&ft);
        ULARGE_INTEGER u;
        u.LowPart = ft.dwLowDateTime;
        u.HighPart = ft.dwHighDateTime;
        const ULONGLONG EPOCH_DELTA_100NS = 116444736000000000ULL;
        ULONGLONG since_epoch_100ns = u.QuadPart - EPOCH_DELTA_100NS;
        ULONGLONG sec = since_epoch_100ns / 10000000ULL;
        ULONGLONG nsec = (since_epoch_100ns % 10000000ULL) * 100ULL;
        s_winBaseTicks = (sec * 40500000ULL + nsec * 40500000ULL / 1000000000ULL);
        LARGE_INTEGER count;
        QueryPerformanceCounter(&count);
        s_qpcBase = count.QuadPart;
    }
}

OSTime wallClockTicks_PC() {
    initClockPlatform();
    LARGE_INTEGER count;
    QueryPerformanceCounter(&count);
    uint64_t elapsedQpc = count.QuadPart - s_qpcBase;
    uint64_t elapsedTicks = (elapsedQpc * 40500000ULL) / s_qpcFreq.QuadPart;
    return (OSTime)(s_winBaseTicks + elapsedTicks);
}

OSTime monotonicTicks_PC() {
    initClockPlatform();
    LARGE_INTEGER count;
    QueryPerformanceCounter(&count);
    return (OSTime)((count.QuadPart * 40500000ULL) / s_qpcFreq.QuadPart);
}

#else
#include <time.h>

OSTime wallClockTicks_PC() {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (OSTime)((uint64_t)ts.tv_sec * 40500000ULL + ((uint64_t)ts.tv_nsec * 81ULL) / 2000ULL);
}

OSTime monotonicTicks_PC() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (OSTime)((uint64_t)ts.tv_sec * 40500000ULL + ((uint64_t)ts.tv_nsec * 81ULL) / 2000ULL);
}
#endif

static OSTime g_startTime = 0;
static OSTime g_legacyMonotonicToEpochOffset = 0;

OSTime getEpochOffset_PC() {
    return g_legacyMonotonicToEpochOffset;
}

void OSInit() {
    g_startTime = wallClockTicks_PC();
    g_legacyMonotonicToEpochOffset = g_startTime - monotonicTicks_PC();
}
