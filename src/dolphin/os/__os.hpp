#ifndef _WIN32

#include <pthread.h>
#include <unistd.h>

#ifdef __APPLE__

#include <CoreFoundation/CoreFoundation.h>

#endif /* __APPLE__ */

#endif /* _WIN32 */

#include <dolphin/os/OSThread.h>
#include <dolphin/os/OSTime.h>

#include <atomic>

OSTime wallClockTicks_PC();

namespace rainfall::os {
void setDenormalFlush();
void notifyAlarmInterruptsEnabled();
bool isInterruptDisabledByCurrentThread();
void bindThreadInterruptSlot(std::atomic<bool>* slot);
void releaseThreadInterruptSlot(std::atomic<bool>* slot);
bool isCurrentOSThreadCancelled();
} // namespace rainfall::os

#include "rainfall/render/rf_host_alloc.h"

#ifdef _WIN32

#include <unordered_map>
#include "rainfall/utility/pc_windows.h"

namespace rainfall {
typedef std::unordered_map<OSMutex*, CRITICAL_SECTION*, std::hash<OSMutex*>,
                           std::equal_to<OSMutex*>,
                           rainfall::HostAllocator<std::pair<OSMutex* const, CRITICAL_SECTION*> > >
    MutexTable;
} // namespace rainfall

rainfall::MutexTable& getMutexTable_PC();
CRITICAL_SECTION* getMutexCS_PC(OSMutex* mutex);
void registerMutex_PC(OSMutex* mutex, CRITICAL_SECTION* cs);

#else

#include <pthread.h>
#include <sched.h>
#include <sys/time.h>
#include <unistd.h>
#include <unordered_map>

namespace rainfall {
typedef std::unordered_map<OSMutex*, pthread_mutex_t*, std::hash<OSMutex*>,
                           std::equal_to<OSMutex*>,
                           rainfall::HostAllocator<std::pair<OSMutex* const, pthread_mutex_t*> > >
    MutexTable;
} // namespace rainfall

rainfall::MutexTable& getMutexTable_PC();
pthread_mutex_t* getMutexPT_PC(OSMutex* mutex);
void registerMutex_PC(OSMutex* mutex, pthread_mutex_t* pm);
namespace rainfall {
typedef std::unordered_map<OSCond*, pthread_cond_t*, std::hash<OSCond*>,
                           std::equal_to<OSCond*>,
                           rainfall::HostAllocator<std::pair<OSCond* const, pthread_cond_t*> > >
    CondTable;
} // namespace rainfall

rainfall::CondTable& getCondTable_PC();
pthread_cond_t* getCondPT_PC(OSCond* cond);

#endif /* _WIN32 */
