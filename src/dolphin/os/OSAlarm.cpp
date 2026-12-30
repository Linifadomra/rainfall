#include "__os.hpp"

#include <dolphin/os.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <limits>
#include <mutex>
#include <new>
#include <thread>
#include <utility>

namespace {

struct AlarmQueue {
    OSAlarm* head = nullptr;
    OSAlarm* tail = nullptr;
};

std::atomic<bool> g_waitingForInterrupts{false};

struct AlarmRuntime {
    std::mutex mutex;
    std::condition_variable cv;
    std::condition_variable cancelCv;
    AlarmQueue queue;
    std::thread dispatcher;
    std::thread::id dispatcherId;
    bool stop = false;
    OSAlarm* runningAlarm = nullptr;
    u32 runningAlarmTag = 0;
    bool cancelRunning = false;
    u32 cancelRunningTag = 0;
};

struct AlarmTeardown {
    AlarmRuntime* rt = nullptr;
    ~AlarmTeardown() {
        if (!rt) {
            return;
        }
        std::thread dispatcher;
        {
            std::lock_guard<std::mutex> lock(rt->mutex);
            rt->stop = true;
            g_waitingForInterrupts.store(false, std::memory_order_seq_cst);
            dispatcher = std::move(rt->dispatcher);
            rt->cv.notify_all();
        }
        if (dispatcher.joinable()) {
#if defined(_WIN32) && defined(RAINFALL_BUILD_SHARED)
            // Never join a thread from DllMain(DLL_PROCESS_DETACH) under the
            // Windows loader lock; rt stays immortal so the thread exits safely.
            dispatcher.detach();
#else
            if (std::this_thread::get_id() == dispatcher.get_id()) {
                dispatcher.detach();
            } else {
                dispatcher.join();
            }
#endif
        }
    }
};

// Placement-new immortal runtime so notifyAlarmInterruptsEnabled() never races
// with mutex/cv teardown and global operator new overrides are not invoked.
AlarmRuntime& getAlarmRuntime() {
    alignas(AlarmRuntime) static unsigned char storage[sizeof(AlarmRuntime)];
    static AlarmRuntime* runtime = new (storage) AlarmRuntime();
    static AlarmTeardown teardown{runtime};
    (void)teardown;
    return *runtime;
}

bool isInQueueLocked(const AlarmRuntime& rt, const OSAlarm* alarm) {
    for (OSAlarm* cur = rt.queue.head; cur != nullptr; cur = cur->next) {
        if (cur == alarm) {
            return true;
        }
    }
    return false;
}

void unlinkLocked(AlarmRuntime& rt, OSAlarm* alarm) {
    if (!isInQueueLocked(rt, alarm)) {
        alarm->prev = nullptr;
        alarm->next = nullptr;
        return;
    }
    if (alarm->prev) {
        alarm->prev->next = alarm->next;
    } else {
        rt.queue.head = alarm->next;
    }
    if (alarm->next) {
        alarm->next->prev = alarm->prev;
    } else {
        rt.queue.tail = alarm->prev;
    }
    alarm->prev = nullptr;
    alarm->next = nullptr;
}

void cancelQueuedByTagLocked(AlarmRuntime& rt, u32 tag, const OSAlarm* skipAlarm = nullptr) {
    OSAlarm* cur = rt.queue.head;
    while (cur != nullptr) {
        OSAlarm* next = cur->next;
        if (cur->tag == tag && cur != skipAlarm) {
            unlinkLocked(rt, cur);
            cur->handler = nullptr;
            cur->fire = 0;
            cur->period = 0;
        }
        cur = next;
    }
}

void insertLocked(AlarmRuntime& rt, OSAlarm* alarm, OSTime fire) {
    unlinkLocked(rt, alarm);
    alarm->fire = fire;

    OSAlarm* prev = nullptr;
    OSAlarm* cur = rt.queue.head;
    while (cur != nullptr && cur->fire <= fire) {
        prev = cur;
        cur = cur->next;
    }

    alarm->prev = prev;
    alarm->next = cur;
    if (prev) {
        prev->next = alarm;
    } else {
        rt.queue.head = alarm;
    }
    if (cur) {
        cur->prev = alarm;
    } else {
        rt.queue.tail = alarm;
    }
}

void dispatcherLoop(AlarmRuntime* rt) {
    rainfall::os::setDenormalFlush();

    std::unique_lock<std::mutex> lock(rt->mutex);
    while (!rt->stop) {
        OSAlarm* head = rt->queue.head;
        if (!head) {
            rt->cv.wait(lock);
            continue;
        }

        const OSTime now = OSGetTime();
        if (head->fire > now) {
            constexpr uint64_t kMaxWaitTicks = static_cast<uint64_t>(OS_MSEC_TO_TICKS(50));
            const uint64_t deltaTicks = static_cast<uint64_t>(head->fire) - static_cast<uint64_t>(now);
            const OSTime clampedTicks = static_cast<OSTime>(deltaTicks > kMaxWaitTicks ? kMaxWaitTicks : deltaTicks);
            const int64_t waitNs = static_cast<int64_t>(OSTicksToNanoseconds(clampedTicks));
            rt->cv.wait_for(lock, std::chrono::nanoseconds(waitNs > 0 ? waitNs : 0));
            continue;
        }

        if (!PC_BeginInterruptCallback()) {
            g_waitingForInterrupts.store(true, std::memory_order_seq_cst);
            if (!PC_BeginInterruptCallback()) {
                rt->cv.wait(lock);
                g_waitingForInterrupts.store(false, std::memory_order_relaxed);
                continue;
            }
            g_waitingForInterrupts.store(false, std::memory_order_relaxed);
        }

        OSAlarm* alarm = head;
        OSAlarmHandler fn = alarm->handler;
        const u32 tag = alarm->tag;
        unlinkLocked(*rt, alarm);

        if (alarm->period > 0) {
            constexpr OSTime kMaxTime = (std::numeric_limits<OSTime>::max)();
            const uint64_t uPeriod = static_cast<uint64_t>(alarm->period);
            OSTime nextFire = (alarm->fire > kMaxTime - alarm->period)
                ? kMaxTime
                : (alarm->fire + alarm->period);
            if (nextFire <= now) {
                const uint64_t behind = static_cast<uint64_t>(now) - static_cast<uint64_t>(nextFire);
                const uint64_t maxRemaining = static_cast<uint64_t>(kMaxTime) - static_cast<uint64_t>(nextFire);
                const uint64_t maxSteps = maxRemaining / uPeriod;
                const uint64_t behindSteps = behind / uPeriod;
                if (behindSteps >= maxSteps) {
                    nextFire = kMaxTime;
                } else {
                    const uint64_t advance = (behindSteps + 1u) * uPeriod;
                    nextFire = static_cast<OSTime>(static_cast<uint64_t>(nextFire) + advance);
                }
            }
            insertLocked(*rt, alarm, nextFire);
        } else {
            alarm->handler = nullptr;
            alarm->fire = 0;
        }

        rt->runningAlarm = alarm;
        rt->runningAlarmTag = tag;
        rt->cancelRunning = false;
        rt->cancelRunningTag = 0;
        lock.unlock();

        OSContext ctx{};
        if (fn) {
            fn(alarm, &ctx);
        }
        // Match GC rfi semantics: restore interrupts on the dispatcher thread
        // if an alarm handler left them disabled.
        (void)OSEnableInterrupts();

        lock.lock();
        if (rt->cancelRunning) {
            // Caller of OSCancelAlarm(alarm) holds alarm alive until cancelCv wakes.
            unlinkLocked(*rt, alarm);
            alarm->handler = nullptr;
            alarm->fire = 0;
            alarm->period = 0;
            rt->cancelRunning = false;
        }
        if (rt->cancelRunningTag != 0) {
            // Only walk live queued nodes (never dereference alarm, which may
            // have been a one-shot freed by its handler).
            cancelQueuedByTagLocked(*rt, rt->cancelRunningTag);
            rt->cancelRunningTag = 0;
        }
        rt->runningAlarm = nullptr;
        rt->runningAlarmTag = 0;
        rt->cancelCv.notify_all();
        lock.unlock();

        PC_EndInterruptCallback();

        lock.lock();
    }
}

void ensureDispatcherLocked(AlarmRuntime& rt) {
    if (!rt.stop && !rt.dispatcher.joinable()) {
        rt.dispatcher = std::thread(dispatcherLoop, &rt);
        rt.dispatcherId = rt.dispatcher.get_id();
    }
}

void armAlarm(OSAlarm* alarm, OSTime fire, OSTime start, OSTime period, OSAlarmHandler handler) {
    if (!alarm) return;
    if (!handler) {
        OSCancelAlarm(alarm);
        return;
    }
    AlarmRuntime& rt = getAlarmRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    alarm->period = period;
    alarm->start = start;
    alarm->handler = handler;
    insertLocked(rt, alarm, fire);
    ensureDispatcherLocked(rt);
    rt.cv.notify_all();
}

} // namespace

namespace rainfall::os {

void notifyAlarmInterruptsEnabled() {
    if (!g_waitingForInterrupts.load(std::memory_order_seq_cst)) {
        return;
    }
    AlarmRuntime& rt = getAlarmRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    if (g_waitingForInterrupts.load(std::memory_order_relaxed)) {
        rt.cv.notify_all();
    }
}

} // namespace rainfall::os

BOOL OSCheckAlarmQueue(void) {
    AlarmRuntime& rt = getAlarmRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    if (rt.queue.head == nullptr && rt.queue.tail == nullptr) {
        return TRUE;
    }
    if (rt.queue.head == nullptr || rt.queue.tail == nullptr) {
        return FALSE;
    }
    if (rt.queue.head->prev != nullptr || rt.queue.tail->next != nullptr) {
        return FALSE;
    }
    OSAlarm* cur = rt.queue.head;
    while (cur->next != nullptr) {
        if (cur->next->prev != cur) {
            return FALSE;
        }
        if (cur->fire > cur->next->fire) {
            return FALSE;
        }
        cur = cur->next;
    }
    return cur == rt.queue.tail ? TRUE : FALSE;
}

void OSInitAlarm(void) {
    (void)getAlarmRuntime();
}

void OSCreateAlarm(OSAlarm* alarm) {
    if (alarm) {
        std::memset(alarm, 0, sizeof(OSAlarm));
    }
}

void OSSetAlarm(OSAlarm* alarm, OSTime tick, OSAlarmHandler handler) {
    if (!alarm || !handler) {
        if (alarm) OSCancelAlarm(alarm);
        return;
    }
    const OSTime now = OSGetTime();
    constexpr OSTime kMaxTime = (std::numeric_limits<OSTime>::max)();
    const OSTime fire = (tick <= 0)
        ? now
        : ((now > kMaxTime - tick) ? kMaxTime : (now + tick));
    armAlarm(alarm, fire, 0, 0, handler);
}

void OSSetAbsAlarm(OSAlarm* alarm, OSTime time, OSAlarmHandler handler) {
    armAlarm(alarm, time, 0, 0, handler);
}

void OSSetPeriodicAlarm(OSAlarm* alarm, OSTime start, OSTime period, OSAlarmHandler handler) {
    OSTime fire = start;
    const OSTime now = OSGetTime();
    if (period > 0 && start < now) {
        fire = start + ((now - start) / period + 1) * period;
    }
    armAlarm(alarm, fire, start, (period > 0) ? period : 0, handler);
}

void OSCancelAlarm(OSAlarm* alarm) {
    if (!alarm) {
        return;
    }
    AlarmRuntime& rt = getAlarmRuntime();
    std::unique_lock<std::mutex> lock(rt.mutex);
    if (rt.runningAlarm == alarm && std::this_thread::get_id() != rt.dispatcherId) {
        // Defer touching the running OSAlarm until its handler finishes.
        rt.cancelRunning = true;
        rt.cancelCv.wait(lock, [&rt, alarm]() {
            return rt.runningAlarm != alarm;
        });
    }
    unlinkLocked(rt, alarm);
    alarm->handler = nullptr;
    alarm->fire = 0;
    alarm->period = 0;
    rt.cv.notify_all();
}

void OSSetAlarmTag(OSAlarm* alarm, u32 tag) {
    if (!alarm) {
        return;
    }
    AlarmRuntime& rt = getAlarmRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    alarm->tag = tag;
    if (rt.runningAlarm == alarm) {
        rt.runningAlarmTag = tag;
    }
}

void OSCancelAlarms(u32 tag) {
    if (tag == 0) {
        return;
    }
    AlarmRuntime& rt = getAlarmRuntime();
    std::unique_lock<std::mutex> lock(rt.mutex);
    const bool offDispatcher = (std::this_thread::get_id() != rt.dispatcherId);
    const bool runningMatches = (rt.runningAlarm != nullptr && rt.runningAlarmTag == tag);
    // Skip rt.runningAlarm in the pre-wait pass so we never mutate an active
    // periodic alarm's fields concurrently while its handler executes.
    cancelQueuedByTagLocked(rt, tag, (offDispatcher && runningMatches) ? rt.runningAlarm : nullptr);
    if (offDispatcher && runningMatches) {
        OSAlarm* target = rt.runningAlarm;
        rt.cancelRunningTag = tag;
        rt.cancelCv.wait(lock, [&rt, target]() {
            return rt.runningAlarm != target;
        });
        cancelQueuedByTagLocked(rt, tag);
    }
    rt.cv.notify_all();
}

void OSSetAlarmUserData(OSAlarm* alarm, void* userData) {
    if (!alarm) {
        return;
    }
    AlarmRuntime& rt = getAlarmRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    alarm->userData = userData;
}

void* OSGetAlarmUserData(const OSAlarm* alarm) {
    if (!alarm) {
        return nullptr;
    }
    AlarmRuntime& rt = getAlarmRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    return alarm->userData;
}
