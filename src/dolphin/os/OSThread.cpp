#include "__os.hpp"

#include <dolphin/os/OSThread.h>
#include <dolphin/os/OSPriv.h>

#ifndef _WIN32
#include <pthread.h>
#endif

#include <string.h>

#if defined(_M_IX86) || defined(_M_X64) || defined(__i386__) || defined(__x86_64__)
#include <xmmintrin.h>
#include <pmmintrin.h>
#endif

#if defined(__GNUC__) || defined(__clang__)
__attribute__((target("sse3")))
#endif
static void pcSetDenormalFlush(void) {
#if defined(_M_IX86) || defined(_M_X64) || defined(__i386__) || defined(__x86_64__)
    _MM_SET_FLUSH_ZERO_MODE(_MM_FLUSH_ZERO_ON);
    _MM_SET_DENORMALS_ZERO_MODE(_MM_DENORMALS_ZERO_ON);
#elif defined(__aarch64__)
    unsigned long long fpcr;
    __asm__ __volatile__("mrs %0, fpcr" : "=r"(fpcr));
    fpcr |= (1ULL << 24);
    __asm__ __volatile__("msr fpcr, %0" : : "r"(fpcr));
#endif
}


static OSThread g_mainThread;
static int g_mainThreadInit = 0;
static thread_local OSThread* t_currentThread = NULL;

#ifndef _WIN32
static pthread_mutex_t g_suspendMutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_suspendCond = PTHREAD_COND_INITIALIZER;
#endif

static OSThread IdleThread;

OSThread* OSSetIdleFunction(OSIdleFunction idleFunction, void* param, void* stack, u32 stackSize) {
    if (idleFunction) {
        if (IdleThread.state != 0 || IdleThread.pcHandle) {
            OSCancelThread(&IdleThread);
        }
        OSCreateThread(&IdleThread, (OSThreadFunc)idleFunction, param, stack, stackSize, OS_PRIORITY_MAX, 1);
        OSResumeThread(&IdleThread);
        return &IdleThread;
    }
    if (IdleThread.state != 0 || IdleThread.pcHandle) {
        OSCancelThread(&IdleThread);
    }
    return NULL;
}

OSThread* OSGetCurrentThread(void) {
    if (__builtin_expect(t_currentThread != nullptr, 1)) {
        return t_currentThread;
    }
    if (!g_mainThreadInit) {
        memset(&g_mainThread, 0, sizeof(OSThread));
        strcpy(g_mainThread.name, "MainThread");
        g_mainThread.priority = 16;
        g_mainThread.state = OS_THREAD_STATE_RUNNING;
        g_mainThreadInit = 1;
    }
    t_currentThread = &g_mainThread;
    return t_currentThread;
}

#ifdef _WIN32
static DWORD WINAPI ThreadEntry(LPVOID param) {
    OSThread* thread = (OSThread*)param;
    t_currentThread = thread;
    pcSetDenormalFlush();
    OSThreadFunc entry = (OSThreadFunc)thread->pcEntry;
    if (entry)
        entry(thread->val);
    return 0;
}
#else
static void* ThreadEntry(void* param) {
    OSThread* thread = (OSThread*)param;
    t_currentThread = thread;
    pcSetDenormalFlush();
    while (!thread->state)
        usleep(100);
    OSThreadFunc entry = (OSThreadFunc)thread->pcEntry;
    if (entry)
        entry(thread->val);
    return NULL;
}
#endif

BOOL OSCreateThread(OSThread* thread, OSThreadFunc func, void* param,
                    void* stack, u32 stackSize,
                    OSPriority priority, u16 attr)
{
    (void)stack;
    (void)stackSize;
    (void)attr;

    if (!thread)
        return FALSE;

    memset(thread, 0, sizeof(OSThread));

    thread->pcEntry = func;
    thread->val = param;
    thread->priority = priority;
    thread->state = 0;

#ifdef _WIN32
    thread->pcHandle = CreateThread(
        NULL, 0, ThreadEntry, thread, CREATE_SUSPENDED, NULL
    );

    return thread->pcHandle != NULL;
#else
    pthread_t pt;

    int rc = pthread_create(&pt, NULL, ThreadEntry, thread);

    if (rc == 0) {
        thread->pcHandle = (void*)pt;
        return TRUE;
    }

    return FALSE;
#endif
}

void OSExitThread(void* val) {
    (void)val;
#ifdef _WIN32
    ExitThread(0);
#else
    pthread_exit(NULL);
#endif
}

void OSCancelThread(OSThread* thread) {
    if (!thread)
        return;
#ifdef _WIN32
    if (thread->pcHandle) {
        TerminateThread((HANDLE)thread->pcHandle, 0);
        CloseHandle((HANDLE)thread->pcHandle);
        thread->pcHandle = NULL;
    }
#elif defined(__ANDROID__)
    if (thread->pcHandle) {
        pthread_detach((pthread_t)thread->pcHandle);
        thread->pcHandle = NULL;
    }
#else
    if (thread->pcHandle) {
        pthread_cancel((pthread_t)thread->pcHandle);
        pthread_detach((pthread_t)thread->pcHandle);
        thread->pcHandle = NULL;
    }
#endif
    thread->state = 0;
    thread->pcEntry = NULL;
    thread->val = NULL;
}

BOOL OSJoinThread(OSThread* thread, void** val) {
    (void)val;
    if (!thread)
        return FALSE;
#ifdef _WIN32
    if (thread->pcHandle) {
        WaitForSingleObject((HANDLE)thread->pcHandle, INFINITE);
        CloseHandle((HANDLE)thread->pcHandle);
        thread->pcHandle = NULL;
        return TRUE;
    }
#else
    if (thread->pcHandle) {
        pthread_join((pthread_t)thread->pcHandle, NULL);
        thread->pcHandle = NULL;
        return TRUE;
    }
#endif
    return FALSE;
}

void OSDetachThread(OSThread* thread) {
    if (!thread)
        return;
#ifdef _WIN32
    if (thread->pcHandle) {
        CloseHandle((HANDLE)thread->pcHandle);
        thread->pcHandle = NULL;
    }
#else
    if (thread->pcHandle) {
        pthread_detach((pthread_t)thread->pcHandle);
        thread->pcHandle = NULL;
    }
#endif
}

s32 OSResumeThread(OSThread* thread) {
    if (!thread)
        return 0;
#ifdef _WIN32
    thread->state = OS_THREAD_STATE_RUNNING;
    if (thread->pcHandle) {
        ResumeThread((HANDLE)thread->pcHandle);
    }
#else
    pthread_mutex_lock(&g_suspendMutex);
    thread->state = OS_THREAD_STATE_RUNNING;
    pthread_cond_broadcast(&g_suspendCond);
    pthread_mutex_unlock(&g_suspendMutex);
#endif
    return 1;
}

s32 OSSuspendThread(OSThread* thread) {
    if (!thread)
        return 0;
#ifdef _WIN32
    thread->state = OS_THREAD_STATE_WAITING;
    if (thread->pcHandle) {
        SuspendThread((HANDLE)thread->pcHandle);
    }
#else
    pthread_mutex_lock(&g_suspendMutex);
    thread->state = OS_THREAD_STATE_WAITING;
    if (thread == t_currentThread) {
        while (thread->state == OS_THREAD_STATE_WAITING) {
            pthread_cond_wait(&g_suspendCond, &g_suspendMutex);
        }
    }
    pthread_mutex_unlock(&g_suspendMutex);
#endif
    return 1;
}

void OSSleepThread(OSThreadQueue* queue) {
    (void)queue;
#ifdef _WIN32
    Sleep(1);
#else
    usleep(1000);
#endif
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
#ifdef _WIN32
    SwitchToThread();
#else
    sched_yield();
#endif
}

BOOL OSIsThreadSuspended(OSThread* thread) {
    return thread && thread->state == OS_THREAD_STATE_WAITING;
}

BOOL OSIsThreadTerminated(OSThread* thread) {
    return thread && thread->state == OS_THREAD_STATE_MORIBUND;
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
    cond->pcNative = NULL;
    cond->pcNativeMagic = 0;
#ifndef _WIN32
    pthread_cond_t* pc = new pthread_cond_t;
    pthread_cond_init(pc, NULL);
    registerCond_PC(cond, pc);
#endif
}

#ifndef _WIN32
void OSWaitCond(OSCond* cond, OSMutex* mutex) {
    pthread_mutex_t* pm = getMutexPT_PC(mutex);
    pthread_cond_t* pc = getCondPT_PC(cond);
    if (!pm || !pc)
        return;
    mutex->count--;
    pthread_cond_wait(pc, pm);
    mutex->count++;
}

void OSSignalCond(OSCond* cond) {
    pthread_cond_t* pc = getCondPT_PC(cond);
    if (pc)
        pthread_cond_broadcast(pc);
}
#else
#include <unordered_map>
#include <mutex>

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

    EnterCriticalSection(&wc->cs);
    const unsigned long long gen = wc->gen;
    OSUnlockMutex(mutex);                     // release only after capturing gen
    while (wc->gen == gen)
        SleepConditionVariableCS(&wc->cv, &wc->cs, INFINITE);
    LeaveCriticalSection(&wc->cs);
    OSLockMutex(mutex);                       // reacquire before returning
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