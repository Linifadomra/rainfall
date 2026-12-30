#include "__os.hpp"

#include <dolphin/os.h>
#include <dolphin/os/OSThread.h>
#include <dolphin/os/OSPriv.h>

#ifndef _WIN32
#include <pthread.h>
#endif

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <new>
#include <string.h>
#include <thread>
#include <unordered_map>

#if defined(_M_ARM64) || defined(_M_ARM64EC)
#include <float.h>
#elif defined(_M_X64) || defined(__x86_64__) || defined(__SSE2__) || defined(__SSE__) || \
    (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
#include <xmmintrin.h>
#endif

namespace {

enum class HandleOwnership : u8 { Active, Claimed, Detached };

struct ThreadEntry {
    OSThread* thread = nullptr;
    void* param = nullptr;
    void* handle = nullptr;
    void* exitVal = nullptr;
    HandleOwnership ownership = HandleOwnership::Active;
    bool parked = true;
    bool exited = false;
    std::atomic<bool> exiting{false};
    std::atomic<bool> cancelled{false};
    std::atomic<bool> interruptsDisabled{false};
    u32 refs = 2; // 1 for table/joiner + 1 for worker thread
};

using ThreadTable = std::unordered_map<
    OSThread*, ThreadEntry*, std::hash<OSThread*>, std::equal_to<OSThread*>,
    rainfall::HostAllocator<std::pair<OSThread* const, ThreadEntry*>>>;

struct ThreadRuntime {
    std::mutex mutex;
    std::condition_variable cond;
    ThreadTable table;
};

// Placement-new immortal runtime avoids exit()-time destruction races and global operator new.
ThreadRuntime& getThreadRuntime() {
    alignas(ThreadRuntime) static unsigned char storage[sizeof(ThreadRuntime)];
    static ThreadRuntime* runtime = new (storage) ThreadRuntime();
    return *runtime;
}

void releaseEntryLocked(ThreadRuntime& rt, ThreadEntry* entry) {
    if (!entry || --entry->refs != 0) return;
    auto it = rt.table.find(entry->thread);
    if (it != rt.table.end() && it->second == entry) rt.table.erase(it);
    entry->~ThreadEntry();
    std::free(entry);
}

void finalizeHandleLocked(ThreadRuntime& rt, ThreadEntry* entry, void* handle, bool joinedOrTerminated) {
#ifdef _WIN32
    CloseHandle((HANDLE)handle);
#else
    (void)handle;
#endif
    entry->handle = nullptr;
    auto it = rt.table.find(entry->thread);
    const bool ownsThreadStruct = (it != rt.table.end() && it->second == entry);
    if (ownsThreadStruct) {
        entry->thread->pcHandle = nullptr;
        entry->thread->suspend = 0;
        entry->thread->state = OS_THREAD_STATE_MORIBUND;
    }
    if (joinedOrTerminated) {
        const bool workerWasAlive = !entry->exited;
        entry->parked = false;
        entry->exited = true;
        if (workerWasAlive) releaseEntryLocked(rt, entry);
    } else {
        entry->ownership = HandleOwnership::Detached;
        if (ownsThreadStruct) rt.table.erase(it);
    }
    releaseEntryLocked(rt, entry);
    rt.cond.notify_all();
}

void closeOrDetachHandle(void* handle) {
    if (!handle) return;
#ifdef _WIN32
    CloseHandle((HANDLE)handle);
#else
    pthread_detach((pthread_t)handle);
#endif
}

OSThread g_mainThread;
std::once_flag g_mainThreadOnce;
std::thread::id g_mainThreadId;
thread_local OSThread* t_currentThread = nullptr;
thread_local ThreadEntry* t_currentEntry = nullptr;

OSThread* currentOSThread() {
    if (t_currentThread) return t_currentThread;
    std::call_once(g_mainThreadOnce, []() {
        memset(&g_mainThread, 0, sizeof(OSThread));
        strcpy(g_mainThread.name, "MainThread");
        g_mainThread.priority = 16;
        g_mainThread.state = OS_THREAD_STATE_RUNNING;
        g_mainThreadId = std::this_thread::get_id();
    });
    if (std::this_thread::get_id() == g_mainThreadId) {
        t_currentThread = &g_mainThread;
        return &g_mainThread;
    }
    return nullptr;
}

void finishCurrentOSThread(OSThread* thread, ThreadEntry* entry, void* retVal, bool updateVal) {
    if (entry) entry->exiting.store(true, std::memory_order_release);
    (void)OSEnableInterrupts();
    rainfall::os::bindThreadInterruptSlot(nullptr);
    t_currentEntry = nullptr;
    ThreadRuntime& rt = getThreadRuntime();
    void* autoDetachHandle = nullptr;
    {
        std::lock_guard<std::mutex> lock(rt.mutex);
        if (entry) {
            if (updateVal) entry->exitVal = retVal;
            entry->parked = false;
            entry->exited = true;
        }
        auto it = thread ? rt.table.find(thread) : rt.table.end();
        const bool ownsThreadStruct = (it != rt.table.end() && it->second == entry);
        if (thread && ownsThreadStruct) {
            if (updateVal) thread->val = retVal;
            thread->suspend = 0;
            thread->state = OS_THREAD_STATE_MORIBUND;
            if (entry && (thread->attr & OS_THREAD_ATTR_DETACH) &&
                entry->ownership == HandleOwnership::Active && entry->handle) {
                entry->ownership = HandleOwnership::Detached;
                autoDetachHandle = entry->handle;
                entry->handle = nullptr;
                thread->pcHandle = nullptr;
                releaseEntryLocked(rt, entry);
            }
        }
        releaseEntryLocked(rt, entry);
        rt.cond.notify_all();
    }
    closeOrDetachHandle(autoDetachHandle);
}

void runThreadEntry(ThreadEntry* entry) {
    OSThread* thread = entry->thread;
    t_currentThread = thread;
    t_currentEntry = entry;
    rainfall::os::bindThreadInterruptSlot(&entry->interruptsDisabled);
    rainfall::os::setDenormalFlush();

    ThreadRuntime& rt = getThreadRuntime();
    OSThreadFunc func = nullptr;
    void* param = nullptr;
    {
        std::unique_lock<std::mutex> lock(rt.mutex);
        auto ownsEntry = [&]() {
            auto it = rt.table.find(thread);
            return it != rt.table.end() && it->second == entry;
        };
        rt.cond.wait(lock, [&]() {
            return !ownsEntry() ||
                   entry->cancelled.load(std::memory_order_acquire) ||
                   thread->suspend <= 0 ||
                   thread->state == OS_THREAD_STATE_MORIBUND;
        });
        entry->parked = false;
        if (!ownsEntry() ||
            entry->cancelled.load(std::memory_order_acquire) ||
            thread->state == OS_THREAD_STATE_MORIBUND) {
            lock.unlock();
            finishCurrentOSThread(thread, entry, nullptr, false);
            return;
        }
        thread->state = OS_THREAD_STATE_RUNNING;
        func = (OSThreadFunc)thread->pcEntry;
        param = entry->param;
    }

    finishCurrentOSThread(thread, entry, func ? func(param) : nullptr, true);
}

#ifdef _WIN32
DWORD WINAPI ThreadEntryProc(LPVOID param) {
    runThreadEntry(static_cast<ThreadEntry*>(param));
    return 0;
}
#else
#if !defined(__ANDROID__) && !defined(__SWITCH__)
void finishCancelledThread(void*) {
    if (t_currentEntry) {
        finishCurrentOSThread(t_currentEntry->thread, t_currentEntry, nullptr, false);
    }
}
#endif

void* ThreadEntryProc(void* param) {
#if defined(__ANDROID__) || defined(__SWITCH__)
    runThreadEntry(static_cast<ThreadEntry*>(param));
#else
    pthread_cleanup_push(finishCancelledThread, nullptr);
    runThreadEntry(static_cast<ThreadEntry*>(param));
    pthread_cleanup_pop(0);
#endif
    return NULL;
}
#endif

// Requires lock held on entry. Unlocks lock when ownJoin is true; keeps lock held otherwise.
// Returns true when the OS thread handle was joined/terminated, false if detached.
bool forceCancelLocked(std::unique_lock<std::mutex>& lock, ThreadRuntime& rt, ThreadEntry* entry,
                       void* handle, bool cooperative, bool allowForce, bool ownJoin) {
    if (!cooperative && allowForce && !entry->exited) {
        rt.cond.wait_for(lock, std::chrono::milliseconds(50), [&]() {
            return entry->exited || !entry->handle;
        });
#ifdef _WIN32
        if (!entry->exited && !entry->exiting.load(std::memory_order_acquire) &&
            entry->handle && WaitForSingleObject((HANDLE)entry->handle, 0) == WAIT_TIMEOUT) {
            TerminateThread((HANDLE)entry->handle, 0);
        }
#elif !defined(__ANDROID__) && !defined(__SWITCH__)
        if (!entry->exited && !entry->exiting.load(std::memory_order_acquire) && entry->handle) {
            pthread_cancel((pthread_t)entry->handle);
        }
#endif
    }
#ifdef _WIN32
    if (ownJoin) {
        lock.unlock();
        WaitForSingleObject((HANDLE)handle, INFINITE);
        return true;
    }
    rt.cond.wait(lock, [&]() { return !entry->handle; });
    return true;
#elif defined(__ANDROID__) || defined(__SWITCH__)
    if (ownJoin) {
        const bool canJoin = cooperative || entry->exited;
        lock.unlock();
        if (canJoin) {
            pthread_join((pthread_t)handle, NULL);
            return true;
        }
        pthread_detach((pthread_t)handle);
        return false;
    }
    rt.cond.wait(lock, [&]() { return !entry->handle; });
    return false;
#else
    if (ownJoin) {
        const bool exited = cooperative ||
            rt.cond.wait_for(lock, std::chrono::seconds(1), [&]() { return entry->exited; });
        lock.unlock();
        if (exited) {
            pthread_join((pthread_t)handle, NULL);
            return true;
        }
        pthread_detach((pthread_t)handle);
        return false;
    }
    rt.cond.wait(lock, [&]() { return !entry->handle; });
    return true;
#endif
}

void checkCancelledCooperative() {
    if (rainfall::os::isCurrentOSThreadCancelled()) {
        OSExitThread(nullptr);
    }
}

OSThread IdleThread;

} // namespace

namespace rainfall::os {

void setDenormalFlush() {
#if defined(_M_ARM64) || defined(_M_ARM64EC)
    unsigned int current = 0;
    (void)_controlfp_s(&current, _DN_FLUSH, _MCW_DN);
#elif defined(__aarch64__)
    unsigned long long fpcr = 0;
    __asm__ __volatile__("mrs %0, fpcr" : "=r"(fpcr));
    fpcr |= (1ULL << 24);
    __asm__ __volatile__("msr fpcr, %0" : : "r"(fpcr));
#elif defined(_M_X64) || defined(__x86_64__) || defined(__SSE2__) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
    _mm_setcsr(_mm_getcsr() | 0x8040u);
#elif defined(__SSE__) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
    _mm_setcsr(_mm_getcsr() | 0x8000u);
#endif
}

bool isCurrentOSThreadCancelled() {
    return t_currentEntry && t_currentEntry->cancelled.load(std::memory_order_acquire);
}

} // namespace rainfall::os

OSThread* OSSetIdleFunction(OSIdleFunction idleFunction, void* param, void* stack, u32 stackSize) {
    bool needsCancel = false;
    {
        std::lock_guard<std::mutex> lock(getThreadRuntime().mutex);
        needsCancel = (IdleThread.state != 0 || IdleThread.pcHandle != nullptr);
    }
    if (needsCancel) OSCancelThread(&IdleThread);
    if (!idleFunction) return NULL;
    OSCreateThread(&IdleThread, (OSThreadFunc)idleFunction, param, stack, stackSize, OS_PRIORITY_MAX, 1);
    OSResumeThread(&IdleThread);
    return &IdleThread;
}

OSThread* OSGetCurrentThread(void) {
    OSThread* cur = currentOSThread();
    return cur ? cur : &g_mainThread;
}

BOOL OSCreateThread(OSThread* thread, OSThreadFunc func, void* param,
                    void* stack, u32 stackSize, OSPriority priority, u16 attr) {
    (void)stack;
    (void)stackSize;
    if (!thread) return FALSE;

    void* mem = std::malloc(sizeof(ThreadEntry));
    if (!mem) return FALSE;
    ThreadEntry* entry = new (mem) ThreadEntry();
    entry->thread = thread;
    entry->param = param;

    ThreadRuntime& rt = getThreadRuntime();
    void* staleHandle = nullptr;
    BOOL ok = FALSE;
    {
        std::lock_guard<std::mutex> lock(rt.mutex);
        auto it = rt.table.find(thread);
        if (it != rt.table.end()) {
            ThreadEntry* prev = it->second;
            prev->cancelled.store(true, std::memory_order_release);
            if (prev->ownership == HandleOwnership::Active) {
                prev->ownership = HandleOwnership::Detached;
                staleHandle = prev->handle;
                prev->handle = nullptr;
                releaseEntryLocked(rt, prev);
            }
            rt.cond.notify_all();
        }
        memset(thread, 0, sizeof(OSThread));
        thread->pcEntry = func;
        thread->priority = priority;
        thread->attr = attr;
        thread->suspend = 1;
        thread->state = OS_THREAD_STATE_READY;
        rt.table[thread] = entry;

        void* handle = nullptr;
#ifdef _WIN32
        handle = CreateThread(NULL, 0, ThreadEntryProc, entry, 0, NULL);
#else
        pthread_t pt;
        if (pthread_create(&pt, NULL, ThreadEntryProc, entry) == 0) {
            handle = (void*)pt;
        }
#endif
        if (!handle) {
            entry->refs = 1;
            releaseEntryLocked(rt, entry);
            thread->suspend = 0;
            thread->state = 0;
        } else {
            entry->handle = handle;
            thread->pcHandle = handle;
            ok = TRUE;
        }
    }
    closeOrDetachHandle(staleHandle);
    return ok;
}

void OSExitThread(void* val) {
    OSThread* cur = currentOSThread();
    if (cur) {
        finishCurrentOSThread(cur, t_currentEntry, val, true);
    } else {
        (void)OSEnableInterrupts();
        rainfall::os::bindThreadInterruptSlot(nullptr);
    }
#ifdef _WIN32
    ExitThread(0);
#else
    pthread_exit(val);
#endif
}

void OSCancelThread(OSThread* thread) {
    if (!thread) return;
    if (thread == currentOSThread()) {
        OSExitThread(nullptr);
        return;
    }

    ThreadRuntime& rt = getThreadRuntime();
    std::unique_lock<std::mutex> lock(rt.mutex);
    auto it = rt.table.find(thread);
    if (it == rt.table.end()) {
        thread->state = OS_THREAD_STATE_MORIBUND;
        thread->suspend = 0;
        rt.cond.notify_all();
        return;
    }
    ThreadEntry* entry = it->second;
    const bool firstCancel = !entry->cancelled.exchange(true, std::memory_order_acq_rel);
    void* handle = entry->handle;
    const bool cooperative = entry->parked || entry->exited || !firstCancel;
    rt.cond.notify_all();

    if (!handle) {
        thread->state = OS_THREAD_STATE_MORIBUND;
        thread->suspend = 0;
        return;
    }

    if (entry->ownership == HandleOwnership::Active) {
        entry->ownership = HandleOwnership::Claimed;
        const bool joined = forceCancelLocked(lock, rt, entry, handle, cooperative, true, true);
        if (joined) rainfall::os::releaseThreadInterruptSlot(&entry->interruptsDisabled);
        lock.lock();
        finalizeHandleLocked(rt, entry, handle, joined);
    } else if (entry->ownership == HandleOwnership::Claimed) {
        entry->refs++;
        (void)forceCancelLocked(lock, rt, entry, handle, cooperative, firstCancel, false);
        releaseEntryLocked(rt, entry);
    }
}

BOOL OSJoinThread(OSThread* thread, void** val) {
    if (!thread || thread == currentOSThread()) return FALSE;
    ThreadRuntime& rt = getThreadRuntime();
    ThreadEntry* entry = nullptr;
    void* handle = nullptr;
    {
        std::lock_guard<std::mutex> lock(rt.mutex);
        if ((thread->attr & OS_THREAD_ATTR_DETACH) != 0) return FALSE;
        auto it = rt.table.find(thread);
        if (it == rt.table.end() || !it->second->handle ||
            it->second->ownership != HandleOwnership::Active) {
            return FALSE;
        }
        entry = it->second;
        entry->ownership = HandleOwnership::Claimed;
        handle = entry->handle;
    }
    const BOOL enabled = OSEnableInterrupts();
#ifdef _WIN32
    WaitForSingleObject((HANDLE)handle, INFINITE);
#else
    pthread_join((pthread_t)handle, NULL);
#endif
    OSRestoreInterrupts(enabled);
    rainfall::os::releaseThreadInterruptSlot(&entry->interruptsDisabled);
    std::lock_guard<std::mutex> lock(rt.mutex);
    if (val) *val = entry->exitVal;
    finalizeHandleLocked(rt, entry, handle, true);
    return TRUE;
}

void OSDetachThread(OSThread* thread) {
    if (!thread) return;
    ThreadRuntime& rt = getThreadRuntime();
    void* handleToClose = nullptr;
    {
        std::lock_guard<std::mutex> lock(rt.mutex);
        thread->attr |= OS_THREAD_ATTR_DETACH;
        auto it = rt.table.find(thread);
        if (it == rt.table.end()) return;
        ThreadEntry* entry = it->second;
        // Keep entry->handle while the thread is still alive so a subsequent
        // OSCancelThread (e.g. JKRThread teardown) can cancel and join cleanly;
        // finishCurrentOSThread auto-detaches on normal exit via OS_THREAD_ATTR_DETACH.
        if (entry->exited && entry->handle && entry->ownership == HandleOwnership::Active) {
            entry->ownership = HandleOwnership::Detached;
            handleToClose = entry->handle;
            entry->handle = nullptr;
            thread->pcHandle = nullptr;
            releaseEntryLocked(rt, entry);
        }
    }
    closeOrDetachHandle(handleToClose);
}

s32 OSResumeThread(OSThread* thread) {
    if (!thread)
        return 0;
    ThreadRuntime& rt = getThreadRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    if (thread->state == OS_THREAD_STATE_MORIBUND) {
        return thread->suspend;
    }
    const s32 prevSuspend = thread->suspend;
    if (prevSuspend > 0) {
        thread->suspend--;
        if (thread->suspend == 0) {
            thread->state = OS_THREAD_STATE_RUNNING;
            rt.cond.notify_all();
        }
    }
    return prevSuspend;
}

s32 OSSuspendThread(OSThread* thread) {
    if (!thread)
        return 0;
    ThreadRuntime& rt = getThreadRuntime();
    std::unique_lock<std::mutex> lock(rt.mutex);
    const bool selfThread = (thread == currentOSThread());
    auto isCancelled = [&]() {
        if (thread->state == OS_THREAD_STATE_MORIBUND) return true;
        if (selfThread && t_currentEntry) {
            return t_currentEntry->cancelled.load(std::memory_order_acquire);
        }
        auto it = rt.table.find(thread);
        return it != rt.table.end() && it->second->cancelled.load(std::memory_order_acquire);
    };
    if (isCancelled()) {
        if (selfThread) {
            lock.unlock();
            OSExitThread(nullptr);
        }
        return thread->suspend;
    }
    const s32 prevSuspend = thread->suspend;
    thread->suspend++;
    if (thread->state == OS_THREAD_STATE_RUNNING) {
        thread->state = OS_THREAD_STATE_WAITING;
    }
    if (selfThread && thread->suspend > 0) {
        if (t_currentEntry) {
            t_currentEntry->parked = true;
        }
        const bool yieldedInterrupts = rainfall::os::isInterruptDisabledByCurrentThread();
        if (yieldedInterrupts) {
            lock.unlock();
            OSEnableInterrupts();
            lock.lock();
        }
        auto ownsSelf = [&]() {
            if (!t_currentEntry) return true;
            auto it = rt.table.find(thread);
            return it != rt.table.end() && it->second == t_currentEntry;
        };
        rt.cond.wait(lock, [&]() {
            return !ownsSelf() ||
                   (t_currentEntry && t_currentEntry->cancelled.load(std::memory_order_acquire)) ||
                   thread->suspend <= 0 ||
                   thread->state == OS_THREAD_STATE_MORIBUND;
        });
        if (t_currentEntry) {
            t_currentEntry->parked = false;
        }
        const bool cancelled = !ownsSelf() ||
                               (t_currentEntry && t_currentEntry->cancelled.load(std::memory_order_acquire)) ||
                               (thread->state == OS_THREAD_STATE_MORIBUND);
        lock.unlock();
        if (cancelled) {
            OSExitThread(nullptr);
        }
        if (yieldedInterrupts) {
            OSDisableInterrupts();
        }
        return prevSuspend;
    }
    return prevSuspend;
}

void OSSleepThread(OSThreadQueue* queue) {
    (void)queue;
    checkCancelledCooperative();
    const BOOL enabled = OSEnableInterrupts();
#ifdef _WIN32
    Sleep(1);
#else
    usleep(1000);
#endif
    OSRestoreInterrupts(enabled);
    checkCancelledCooperative();
}

void OSWakeupThread(OSThreadQueue* queue) {
    (void)queue;
}

BOOL OSSetThreadPriority(OSThread* thread, OSPriority priority) {
    if (!thread)
        return FALSE;
    thread->priority = priority;
    return TRUE;
}

OSPriority OSGetThreadPriority(OSThread* thread) {
    return thread ? thread->priority : 16;
}

void OSYieldThread(void) {
    checkCancelledCooperative();
#ifdef _WIN32
    SwitchToThread();
#else
    sched_yield();
#endif
    checkCancelledCooperative();
}

BOOL OSIsThreadSuspended(OSThread* thread) {
    if (!thread)
        return FALSE;
    ThreadRuntime& rt = getThreadRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    return thread->suspend > 0 ? TRUE : FALSE;
}

BOOL OSIsThreadTerminated(OSThread* thread) {
    if (!thread)
        return FALSE;
    ThreadRuntime& rt = getThreadRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    return thread->state == OS_THREAD_STATE_MORIBUND ? TRUE : FALSE;
}

s32 OSDisableScheduler(void) {
    return 0;
}

s32 OSEnableScheduler(void) {
    return 0;
}

s32 OSCheckActiveThreads(void) {
    return 1;
}

void OSInitThreadQueue(OSThreadQueue* queue) {
    if (queue) {
        queue->head = NULL;
        queue->tail = NULL;
    }
}

void OSInitCond(OSCond* cond) {
    if (!cond)
        return;
    cond->queue.head = NULL;
    cond->queue.tail = NULL;
#ifndef _WIN32
    pthread_cond_t* pc = new pthread_cond_t;
    pthread_cond_init(pc, NULL);
    getCondTable_PC()[cond] = pc;
#endif
}

#ifndef _WIN32
void OSWaitCond(OSCond* cond, OSMutex* mutex) {
    pthread_mutex_t* pm = getMutexPT_PC(mutex);
    pthread_cond_t* pc = getCondPT_PC(cond);
    if (!pm || !pc)
        return;
    mutex->count--;
    const BOOL enabled = OSEnableInterrupts();
    pthread_cond_wait(pc, pm);
    OSRestoreInterrupts(enabled);
    mutex->count++;
}

void OSSignalCond(OSCond* cond) {
    pthread_cond_t* pc = getCondPT_PC(cond);
    if (pc)
        pthread_cond_broadcast(pc);
}
#else
namespace {
    struct WinCond {
        CRITICAL_SECTION cs;
        CONDITION_VARIABLE cv;
        unsigned long long gen = 0;
        WinCond() { InitializeCriticalSection(&cs); InitializeConditionVariable(&cv); }
    };

    std::unordered_map<OSCond*, WinCond*> g_winConds;
    std::mutex g_winCondsMutex;

    WinCond* getWinCond(OSCond* cond) {
        std::lock_guard<std::mutex> lock(g_winCondsMutex);
        auto it = g_winConds.find(cond);
        if (it != g_winConds.end()) return it->second;
        WinCond* wc = new WinCond();   // lazily create if OSInitCond wasn't called
        g_winConds[cond] = wc;
        return wc;
    }
}

void OSWaitCond(OSCond* cond, OSMutex* mutex) {
    if (!cond || !mutex) return;
    WinCond* wc = getWinCond(cond);

    const BOOL enabled = OSEnableInterrupts();
    EnterCriticalSection(&wc->cs);
    const unsigned long long gen = wc->gen;
    OSUnlockMutex(mutex);                     // release only after capturing gen
    while (wc->gen == gen)
        SleepConditionVariableCS(&wc->cv, &wc->cs, INFINITE);
    LeaveCriticalSection(&wc->cs);
    OSLockMutex(mutex);                       // reacquire before returning
    OSRestoreInterrupts(enabled);
}

void OSSignalCond(OSCond* cond) {
    if (!cond) return;
    WinCond* wc = getWinCond(cond);
    EnterCriticalSection(&wc->cs);
    wc->gen++;
    WakeAllConditionVariable(&wc->cv);
    LeaveCriticalSection(&wc->cs);
}
#endif

OSSwitchThreadCallback OSSetSwitchThreadCallback(OSSwitchThreadCallback callback) {
    (void)callback;
    return NULL;
}

void __OSReschedule(void) {}