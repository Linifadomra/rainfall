/**
 * os_pc.cpp
 *
 * PC implementations of GameCube/Wii OS functions.
 * This is the authoritative source for OS functions on PC.
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <atomic>
#include <chrono>
#include <thread>
#include "dolphin/os.h"
#include "dolphin/os/OSMessage.h"
#include "dolphin/os/OSThread.h"

#include <rainfall/dbg.h>
#include <rainfall/log.h>
#include "os/__os.hpp"

extern "C" {

// =============================================================================
// TIME IMPLEMENTATION
// =============================================================================

static int g_timeInitialized = 0;

#ifdef _WIN32
static LARGE_INTEGER g_startTime;
static LARGE_INTEGER g_frequency;
#else
static struct timespec g_startTime;
#endif

static void InitTime(void) {
    if (!g_timeInitialized) {
#ifdef _WIN32
        QueryPerformanceFrequency(&g_frequency);
        QueryPerformanceCounter(&g_startTime);
#else
        clock_gettime(CLOCK_MONOTONIC, &g_startTime);
#endif
        g_timeInitialized = 1;
    }
}

// =============================================================================
// MUTEX IMPLEMENTATION
// =============================================================================

void OSInitMutex(OSMutex* mutex) {
    if (!mutex)
        return;
    memset(mutex, 0, sizeof(OSMutex));
#ifdef _WIN32
    CRITICAL_SECTION* cs = new CRITICAL_SECTION;
    InitializeCriticalSection(cs);
    registerMutex_PC(mutex, cs);
#else
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_t* pm = new pthread_mutex_t;
    pthread_mutex_init(pm, &attr);
    pthread_mutexattr_destroy(&attr);
    registerMutex_PC(mutex, pm);
#endif
}

void OSLockMutex(OSMutex* mutex) {
    if (!mutex)
        return;
#ifdef _WIN32
    CRITICAL_SECTION* cs = getMutexCS_PC(mutex);
    if (cs && !TryEnterCriticalSection(cs)) {
        const BOOL enabled = OSEnableInterrupts();
        EnterCriticalSection(cs);
        OSRestoreInterrupts(enabled);
    }
#else
    pthread_mutex_t* pm = getMutexPT_PC(mutex);
    if (pm && pthread_mutex_trylock(pm) != 0) {
        const BOOL enabled = OSEnableInterrupts();
        pthread_mutex_lock(pm);
        OSRestoreInterrupts(enabled);
    }
#endif
    mutex->count++;
}

void OSUnlockMutex(OSMutex* mutex) {
    if (!mutex)
        return;
    mutex->count--;
#ifdef _WIN32
    CRITICAL_SECTION* cs = getMutexCS_PC(mutex);
    if (cs)
        LeaveCriticalSection(cs);
#else
    pthread_mutex_t* pm = getMutexPT_PC(mutex);
    if (pm)
        pthread_mutex_unlock(pm);
#endif
}

BOOL OSTryLockMutex(OSMutex* mutex) {
    if (!mutex)
        return FALSE;
#ifdef _WIN32
    CRITICAL_SECTION* cs = getMutexCS_PC(mutex);
    if (cs && TryEnterCriticalSection(cs)) {
        mutex->count++;
        return TRUE;
    }
    return FALSE;
#else
    pthread_mutex_t* pm = getMutexPT_PC(mutex);
    if (pm && pthread_mutex_trylock(pm) == 0) {
        mutex->count++;
        return TRUE;
    }
    return FALSE;
#endif
}

// =============================================================================
// MESSAGE QUEUE IMPLEMENTATION
// =============================================================================

void OSInitMessageQueue(OSMessageQueue* queue, OSMessage* messages, s32 count) {
    if (!queue)
        return;

    queue->messages = messages;
    queue->capacity = count;
    queue->count = 0;
    queue->head = 0;
    queue->tail = 0;

#ifdef _WIN32
    InitializeCriticalSection((CRITICAL_SECTION*)queue->cs);
    InitializeConditionVariable((CONDITION_VARIABLE*)queue->cv);
#else
    pthread_mutex_t* m = new pthread_mutex_t;
    pthread_cond_t* c = new pthread_cond_t;
    pthread_mutex_init(m, NULL);
    pthread_cond_init(c, NULL);
    queue->mutex[0] = m;
    queue->cond[0] = c;
#endif
}

BOOL OSSendMessage(OSMessageQueue* queue, OSMessage msg, s32 flags) {
    if (!queue || !queue->messages)
        return FALSE;

    BOOL enabled = TRUE;
#ifdef _WIN32
    EnterCriticalSection((CRITICAL_SECTION*)queue->cs);
    if (queue->count >= queue->capacity) {
        if (flags == OS_MESSAGE_NOBLOCK) {
            LeaveCriticalSection((CRITICAL_SECTION*)queue->cs);
            return FALSE;
        }
        enabled = OSEnableInterrupts();
        ULONGLONG waitStart = GetTickCount64();
        while (queue->count >= queue->capacity) {
            SleepConditionVariableCS((CONDITION_VARIABLE*)queue->cv, (CRITICAL_SECTION*)queue->cs,
                                     INFINITE);
        }
        ULONGLONG waited = GetTickCount64() - waitStart;
        if (waited > 5) {
            static ULONGLONG s_lastWarn = 0;
            ULONGLONG now = GetTickCount64();
            if (now - s_lastWarn > 500) {
                s_lastWarn = now;
                rainfall::logging::warn("os", "OSSendMessage blocked %llu ms (queue=%p cap=%d)",
                        (unsigned long long)waited, (void*)queue, (int)queue->capacity);
            }
        }
    }
    queue->messages[queue->tail] = msg;
    queue->tail = (queue->tail + 1) % queue->capacity;
    queue->count++;
    WakeAllConditionVariable((CONDITION_VARIABLE*)queue->cv);
    LeaveCriticalSection((CRITICAL_SECTION*)queue->cs);
#else
    {
        pthread_mutex_t* m = (pthread_mutex_t*)queue->mutex[0];
        pthread_cond_t* c = (pthread_cond_t*)queue->cond[0];
        pthread_mutex_lock(m);
        if (queue->count >= queue->capacity) {
            if (flags == OS_MESSAGE_NOBLOCK) {
                pthread_mutex_unlock(m);
                return FALSE;
            }
            enabled = OSEnableInterrupts();
            while (queue->count >= queue->capacity)
                pthread_cond_wait(c, m);
        }
        queue->messages[queue->tail] = msg;
        queue->tail = (queue->tail + 1) % queue->capacity;
        queue->count++;
        pthread_cond_broadcast(c);
        pthread_mutex_unlock(m);
    }
#endif
    if (!enabled) {
        OSDisableInterrupts();
    }
    return TRUE;
}

BOOL OSReceiveMessage(OSMessageQueue* queue, OSMessage* msg, s32 flags) {
    if (!queue || !queue->messages)
        return FALSE;

    BOOL enabled = TRUE;
#ifdef _WIN32
    EnterCriticalSection((CRITICAL_SECTION*)queue->cs);
    if (queue->count == 0 && flags != OS_MESSAGE_NOBLOCK) {
        enabled = OSEnableInterrupts();
    }
    while (queue->count == 0) {
        if (flags == OS_MESSAGE_NOBLOCK) {
            LeaveCriticalSection((CRITICAL_SECTION*)queue->cs);
            return FALSE;
        }
        SleepConditionVariableCS((CONDITION_VARIABLE*)queue->cv, (CRITICAL_SECTION*)queue->cs,
                                 INFINITE);
    }
    if (msg)
        *msg = queue->messages[queue->head];
    queue->head = (queue->head + 1) % queue->capacity;
    queue->count--;
    WakeAllConditionVariable((CONDITION_VARIABLE*)queue->cv);
    LeaveCriticalSection((CRITICAL_SECTION*)queue->cs);
#else
    {
        pthread_mutex_t* m = (pthread_mutex_t*)queue->mutex[0];
        pthread_cond_t* c = (pthread_cond_t*)queue->cond[0];
        pthread_mutex_lock(m);
        if (queue->count == 0 && flags != OS_MESSAGE_NOBLOCK) {
            enabled = OSEnableInterrupts();
        }
        while (queue->count == 0) {
            if (flags == OS_MESSAGE_NOBLOCK) {
                pthread_mutex_unlock(m);
                return FALSE;
            }
            pthread_cond_wait(c, m);
        }
        if (msg)
            *msg = queue->messages[queue->head];
        queue->head = (queue->head + 1) % queue->capacity;
        queue->count--;
        pthread_cond_broadcast(c);
        pthread_mutex_unlock(m);
    }
#endif
    if (!enabled) {
        OSDisableInterrupts();
    }
    return TRUE;
}

BOOL OSJamMessage(OSMessageQueue* queue, OSMessage msg, s32 flags) {
    if (!queue || !queue->messages)
        return FALSE;

#ifdef _WIN32
    EnterCriticalSection((CRITICAL_SECTION*)queue->cs);
#else
    pthread_mutex_t* m = (pthread_mutex_t*)queue->mutex[0];
    pthread_cond_t* c = (pthread_cond_t*)queue->cond[0];
    pthread_mutex_lock(m);
#endif

    if (queue->count >= queue->capacity) {
#ifdef _WIN32
        LeaveCriticalSection((CRITICAL_SECTION*)queue->cs);
#else
        pthread_mutex_unlock(m);
#endif
        return FALSE;
    }

    queue->head = (queue->head - 1 + queue->capacity) % queue->capacity;
    queue->messages[queue->head] = msg;
    queue->count++;

#ifdef _WIN32
    WakeAllConditionVariable((CONDITION_VARIABLE*)queue->cv);
    LeaveCriticalSection((CRITICAL_SECTION*)queue->cs);
#else
    pthread_cond_broadcast(c);
    pthread_mutex_unlock(m);
#endif
    return TRUE;
}

// =============================================================================
// CONSOLE/REPORTING
// =============================================================================

static int g_reportEnabled = 1;

void OSReportInit(void) {
    g_reportEnabled = 1;
}

void OSReportEnable(void) {
    g_reportEnabled = 1;
}

void OSReportDisable(void) {
    g_reportEnabled = 0;
}

void OSPanic(const char* file, int line, const char* msg, ...) {
    va_list args;
    va_start(args, msg);

    fprintf(stderr, "\n*** PANIC ***\n");
    fprintf(stderr, "File: %s, Line: %d\n", file, line);
    vfprintf(stderr, msg, args);
    fprintf(stderr, "\n");

    va_end(args);

#ifdef PLATFORM_PC
    DEBUG_TRAP();
#else
    abort();
#endif
}

void OSReport_FatalError(const char* msg, ...) {
    va_list args;
    va_start(args, msg);

    fprintf(stderr, "\n*** FATAL ERROR ***\n");
    vfprintf(stderr, msg, args);
    fprintf(stderr, "\n");

    va_end(args);
}

void OSRestart(int val) {
    OSReport_FatalError("OSRestart CALLED (val %d)\n", val);
}

// TODO: stub
void OSReturnToMenu(void) {}
void OSRebootSystem(void) {}
void OSShutdownSystem(void) {}

void OSSleepTicks(OSTime ticks) {
    if (ticks <= 0) {
        return;
    }

    std::this_thread::sleep_for(std::chrono::nanoseconds(OSTicksToNanoseconds(ticks)));
}

// =============================================================================
// MEMORY ALLOCATION
// =============================================================================

static u8 g_arenaLo[1024 * 1024];
static u32 g_arenaOffset = 0;

void* OSAllocFromArenaLo(u32 size, u32 align) {
    u32 alignedOffset = (g_arenaOffset + align - 1) & ~(align - 1);

    if (alignedOffset + size > sizeof(g_arenaLo)) {
        rainfall::logging::error("os", "arena allocation failed: out of memory");
        return NULL;
    }

    void* ptr = &g_arenaLo[alignedOffset];
    g_arenaOffset = alignedOffset + size;

    return ptr;
}

void* OSAllocFromMEM1ArenaLo(u32 size, u32 align) {
    return OSAllocFromArenaLo(size, align);
}

// =============================================================================
// MISC
// =============================================================================

static std::atomic<u32> g_osSoundMode{OS_SOUND_MODE_STEREO};

u32 OSGetSoundMode(void) {
    return g_osSoundMode.load(std::memory_order_acquire);
}

void OSSetSoundMode(u32 mode) {
    const u32 normalized = (mode == OS_SOUND_MODE_MONO) ? OS_SOUND_MODE_MONO : OS_SOUND_MODE_STEREO;
    g_osSoundMode.store(normalized, std::memory_order_release);
}

u16 OSGetFontEncode(void) {
    return OS_FONT_ENCODE_ANSI;
}

void OSInitFastCast(void) {}

void DCZeroRange(void* addr, u32 size) {
    if (addr) {
        memset(addr, 0, size);
    }
}

static u8 g_osLanguage = 0; // OS_LANGUAGE_ENGLISH is 0
u8 OSGetLanguage(void) {
    return g_osLanguage;
}

void OSSetLanguage(u8 language) {
    g_osLanguage = language;
}

static u32 g_osEuRgb60Mode = 1; // Default to 60Hz for PAL
u32 OSGetEuRgb60Mode(void) {
    return g_osEuRgb60Mode;
}

void OSSetEuRgb60Mode(u32 mode) {
    g_osEuRgb60Mode = mode;
}

}  // extern "C"
