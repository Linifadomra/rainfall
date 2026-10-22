#ifndef _WIN32

#include <pthread.h>
#include <unistd.h>

#ifdef __APPLE__

#include <CoreFoundation/CoreFoundation.h>

#endif /* __APPLE__ */

#endif /* _WIN32 */

#include <dolphin/os/OSThread.h>
#include <dolphin/os/OSTime.h>

OSTime wallClockTicks_PC();
OSTime getEpochOffset_PC();

#include "rainfall/render/rf_host_alloc.h"

#ifdef _WIN32

#include "rainfall/utility/pc_windows.h"

inline CRITICAL_SECTION* getMutexCS_PC(OSMutex* mutex) {
    if (!mutex || mutex->pcNativeMagic != RF_OS_NATIVE_MAGIC) {
        return NULL;
    }
    return (CRITICAL_SECTION*)mutex->pcNative;
}

inline void registerMutex_PC(OSMutex* mutex, CRITICAL_SECTION* cs) {
    if (mutex) {
        mutex->pcNative = cs;
        mutex->pcNativeMagic = RF_OS_NATIVE_MAGIC;
    }
}

#else

#include <pthread.h>
#include <sched.h>
#include <sys/time.h>
#include <unistd.h>

inline pthread_mutex_t* getMutexPT_PC(OSMutex* mutex) {
    if (!mutex || mutex->pcNativeMagic != RF_OS_NATIVE_MAGIC) {
        return NULL;
    }
    return (pthread_mutex_t*)mutex->pcNative;
}

inline void registerMutex_PC(OSMutex* mutex, pthread_mutex_t* pm) {
    if (mutex) {
        mutex->pcNative = pm;
        mutex->pcNativeMagic = RF_OS_NATIVE_MAGIC;
    }
}

inline pthread_cond_t* getCondPT_PC(OSCond* cond) {
    if (!cond || cond->pcNativeMagic != RF_OS_NATIVE_MAGIC) {
        return NULL;
    }
    return (pthread_cond_t*)cond->pcNative;
}

inline void registerCond_PC(OSCond* cond, pthread_cond_t* pc) {
    if (cond) {
        cond->pcNative = pc;
        cond->pcNativeMagic = RF_OS_NATIVE_MAGIC;
    }
}

OSTime monotonicTicks_PC();
OSTime wallClockTicks_PC();
OSTime getEpochOffset_PC();

#endif /* _WIN32 */
