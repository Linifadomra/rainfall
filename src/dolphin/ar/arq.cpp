#include <cstring>
#include <mutex>
#include <new>

#include <dolphin/ar.h>
#include <dolphin/arq.h>

#include "__ar.h"
#include "dolphin/gx/GXPriv.h"
#include "dolphin/os.h"

#if DEBUG
const char* __ARQVersion = "<< Dolphin SDK - ARQ\tdebug build: Apr  5 2004 03:56:20 (0x2301) >>";
#else
const char* __ARQVersion = "<< Dolphin SDK - ARQ\trelease build: Apr  5 2004 04:15:04 (0x2301) >>";
#endif

namespace {

struct ArqRuntime {
    std::mutex mutex;
    ARQRequest* queueHi = nullptr;
    ARQRequest* tailHi = nullptr;
    ARQRequest* queueLo = nullptr;
    ARQRequest* tailLo = nullptr;
    ARQRequest* queueTemp = nullptr;
    ARQRequest* tailTemp = nullptr;
    ARQRequest* pendingLo = nullptr;
    u32 chunkSize = 0x1000;
    BOOL initFlag = FALSE;
};

// Placement-new immortal runtime avoids static destruction races at process exit
// and does not invoke global operator new overrides.
ArqRuntime& getArqRuntime() {
    alignas(ArqRuntime) static unsigned char storage[sizeof(ArqRuntime)];
    static ArqRuntime* runtime = new (storage) ArqRuntime();
    return *runtime;
}

void copyAramTransfer(u32 type, uintptr_t source, uintptr_t dest, u32 length) {
    if (length == 0) {
        return;
    }
    u8* aram = static_cast<u8*>(ARGetBasePointer());
    if (!aram) {
        return;
    }
    if (type == ARQ_TYPE_MRAM_TO_ARAM) {
        std::memcpy(aram + dest, reinterpret_cast<const void*>(source), length);
    } else {
        std::memcpy(reinterpret_cast<void*>(dest), aram + source, length);
    }
}

bool stepNextRequestLocked(ArqRuntime& rt, ARQRequest*& outReq, ARQCallback& outCb) {
    outReq = nullptr;
    outCb = nullptr;

    if (rt.queueHi) {
        ARQRequest* req = rt.queueHi;
        rt.queueHi = req->next;
        if (!rt.queueHi) {
            rt.tailHi = nullptr;
        }
        req->next = nullptr;

        copyAramTransfer(req->type, req->source, req->dest, req->length);

        outReq = req;
        outCb = req->callback;
        return true;
    }

    if (!rt.pendingLo && rt.queueLo) {
        rt.pendingLo = rt.queueLo;
        rt.queueLo = rt.queueLo->next;
        if (!rt.queueLo) {
            rt.tailLo = nullptr;
        }
        rt.pendingLo->next = nullptr;
    }

    if (rt.pendingLo) {
        ARQRequest* req = rt.pendingLo;
        const u32 chunkSize = rt.chunkSize ? rt.chunkSize : ARQ_DMA_ALIGNMENT;

        while (req->length > chunkSize) {
            copyAramTransfer(req->type, req->source, req->dest, chunkSize);
            req->length -= chunkSize;
            req->source += chunkSize;
            req->dest += chunkSize;
        }

        const u32 finalLen = req->length;
        req->length = 0;
        copyAramTransfer(req->type, req->source, req->dest, finalLen);

        rt.pendingLo = nullptr;
        outReq = req;
        outCb = req->callback;
        return true;
    }

    return false;
}

void drainArqQueueLocked(ArqRuntime& rt, std::unique_lock<std::mutex>& lock) {
    for (;;) {
        ARQRequest* completedReq = nullptr;
        ARQCallback completedCb = nullptr;
        if (!stepNextRequestLocked(rt, completedReq, completedCb)) {
            break;
        }
        // Release the ARQ lock before invoking user callbacks so callbacks can
        // block on other queues or re-enter ARQPostRequest without deadlocking.
        lock.unlock();
        if (completedCb) {
            completedCb(reinterpret_cast<uintptr_t>(completedReq));
        }
        lock.lock();
    }
}

template <typename Pred>
void removeMatchingLocked(ARQRequest*& head, ARQRequest*& tail, Pred&& shouldRemove) {
    ARQRequest* prev = nullptr;
    ARQRequest* cur = head;
    while (cur) {
        ARQRequest* next = cur->next;
        if (shouldRemove(cur)) {
            if (prev) {
                prev->next = next;
            } else {
                head = next;
            }
            cur->next = nullptr;
        } else {
            prev = cur;
        }
        cur = next;
    }
    tail = prev;
}

} // namespace

void __ARQPopTaskQueueHi(void) {
    ArqRuntime& rt = getArqRuntime();
    std::unique_lock<std::mutex> lock(rt.mutex);
    if (!rt.queueHi) {
        return;
    }
    ARQRequest* req = rt.queueHi;
    rt.queueHi = req->next;
    if (!rt.queueHi) {
        rt.tailHi = nullptr;
    }
    req->next = nullptr;

    copyAramTransfer(req->type, req->source, req->dest, req->length);
    ARQCallback cb = req->callback;
    lock.unlock();
    if (cb) {
        cb(reinterpret_cast<uintptr_t>(req));
    }
}

void __ARQServiceQueueLo(void) {
    ArqRuntime& rt = getArqRuntime();
    std::unique_lock<std::mutex> lock(rt.mutex);
    if (!rt.pendingLo && rt.queueLo) {
        rt.pendingLo = rt.queueLo;
        rt.queueLo = rt.queueLo->next;
        if (!rt.queueLo) {
            rt.tailLo = nullptr;
        }
        rt.pendingLo->next = nullptr;
    }

    if (!rt.pendingLo) {
        return;
    }

    ARQRequest* req = rt.pendingLo;
    const u32 chunkSize = rt.chunkSize ? rt.chunkSize : ARQ_DMA_ALIGNMENT;
    if (req->length <= chunkSize) {
        const u32 len = req->length;
        req->length = 0;
        copyAramTransfer(req->type, req->source, req->dest, len);
        rt.pendingLo = nullptr;
        ARQCallback cb = req->callback;
        lock.unlock();
        if (cb) {
            cb(reinterpret_cast<uintptr_t>(req));
        }
    } else {
        copyAramTransfer(req->type, req->source, req->dest, chunkSize);
        req->length -= chunkSize;
        req->source += chunkSize;
        req->dest += chunkSize;
    }
}

void __ARQCallbackHack(uintptr_t unused) { (void)unused; }

void __ARQInterruptServiceRoutine(void) {
    ArqRuntime& rt = getArqRuntime();
    std::unique_lock<std::mutex> lock(rt.mutex);
    drainArqQueueLocked(rt, lock);
}

void __ARQInitTempQueue(void) {
    ArqRuntime& rt = getArqRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    rt.queueTemp = nullptr;
    rt.tailTemp = nullptr;
}

void __ARQPushTempQueue(ARQRequest* task) {
    if (!task) {
        return;
    }
    ArqRuntime& rt = getArqRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    task->next = nullptr;
    if (!rt.queueTemp) {
        rt.queueTemp = task;
        rt.tailTemp = task;
    } else {
        rt.tailTemp->next = task;
        rt.tailTemp = task;
    }
}

void ARQInit(void) {
    ArqRuntime& rt = getArqRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    if (rt.initFlag != TRUE) {
        OSRegisterVersion(__ARQVersion);

        rt.queueHi = nullptr;
        rt.tailHi = nullptr;
        rt.queueLo = nullptr;
        rt.tailLo = nullptr;
        rt.pendingLo = nullptr;
        rt.chunkSize = 0x1000;
        // ARRegisterDMACallback is a lock-free atomic exchange, so register it
        // before publishing initFlag to avoid concurrent init/callback races.
        ARRegisterDMACallback(__ARQInterruptServiceRoutine);
        rt.initFlag = TRUE;
    }
}

void ARQReset(void) {
    ArqRuntime& rt = getArqRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    rt.initFlag = FALSE;
}

void ARQPostRequest(ARQRequest* request, u32 owner, u32 type, u32 priority, uintptr_t source, uintptr_t dest,
                    u32 length, ARQCallback callback) {
    ASSERTLINE(437, request);
    ASSERTLINE(438, (type == ARQ_TYPE_MRAM_TO_ARAM) || (type == ARQ_TYPE_ARAM_TO_MRAM));
    ASSERTLINE(439, (priority == ARQ_PRIORITY_LOW) || (priority == ARQ_PRIORITY_HIGH));
    ASSERTLINE(442, (length % ARQ_DMA_ALIGNMENT) == 0);
    if (!request) {
        return;
    }

    request->next = nullptr;
    request->owner = owner;
    request->type = type;
    request->priority = priority;
    request->source = source;
    request->dest = dest;
    request->length = length;
    request->callback = callback ? callback : __ARQCallbackHack;

    ArqRuntime& rt = getArqRuntime();
    std::unique_lock<std::mutex> lock(rt.mutex);
    switch (priority) {
    case ARQ_PRIORITY_LOW:
        if (rt.queueLo) {
            rt.tailLo->next = request;
        } else {
            rt.queueLo = request;
        }
        rt.tailLo = request;
        break;
    case ARQ_PRIORITY_HIGH:
        if (rt.queueHi) {
            rt.tailHi->next = request;
        } else {
            rt.queueHi = request;
        }
        rt.tailHi = request;
        break;
    }

    drainArqQueueLocked(rt, lock);
}

void ARQRemoveRequest(ARQRequest* request) {
    ArqRuntime& rt = getArqRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    removeMatchingLocked(rt.queueHi, rt.tailHi, [request](ARQRequest* cur) { return cur == request; });
    removeMatchingLocked(rt.queueLo, rt.tailLo, [request](ARQRequest* cur) { return cur == request; });
}

void ARQRemoveOwnerRequest(u32 owner) {
    ArqRuntime& rt = getArqRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    removeMatchingLocked(rt.queueHi, rt.tailHi, [owner](ARQRequest* cur) { return cur->owner == owner; });
    removeMatchingLocked(rt.queueLo, rt.tailLo, [owner](ARQRequest* cur) { return cur->owner == owner; });
}

void ARQFlushQueue(void) {
    ArqRuntime& rt = getArqRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    rt.queueHi = nullptr;
    rt.tailHi = nullptr;
    rt.queueLo = nullptr;
    rt.tailLo = nullptr;
}

void ARQSetChunkSize(u32 size) {
    u32 aligned;
    if (size == 0) {
        aligned = ARQ_DMA_ALIGNMENT;
    } else if (size > (0xFFFFFFFFu - (ARQ_DMA_ALIGNMENT - 1u))) {
        aligned = 0xFFFFFFFFu & ~(ARQ_DMA_ALIGNMENT - 1u);
    } else {
        const u32 rem = size & (ARQ_DMA_ALIGNMENT - 1u);
        aligned = rem ? (size + (ARQ_DMA_ALIGNMENT - rem)) : size;
    }
    ArqRuntime& rt = getArqRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    rt.chunkSize = aligned;
}

u32 ARQGetChunkSize(void) {
    ArqRuntime& rt = getArqRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    return rt.chunkSize;
}

BOOL ARQCheckInit(void) {
    ArqRuntime& rt = getArqRuntime();
    std::lock_guard<std::mutex> lock(rt.mutex);
    return rt.initFlag;
}
