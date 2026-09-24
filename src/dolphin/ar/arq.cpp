#include <dolphin/arq.h>
#include <dolphin/ar.h>
#include <mutex>

#include "__ar.h"
#include "dolphin/gx/GXPriv.h"
#include "dolphin/os.h"

#if DEBUG
const char* __ARQVersion = "<< Dolphin SDK - ARQ\tdebug build: Apr  5 2004 03:56:20 (0x2301) >>";
#else
const char* __ARQVersion = "<< Dolphin SDK - ARQ\trelease build: Apr  5 2004 04:15:04 (0x2301) >>";
#endif

static ARQRequest* __ARQRequestQueueHi;
static ARQRequest* __ARQRequestTailHi;
static ARQRequest* __ARQRequestQueueLo;
static ARQRequest* __ARQRequestTailLo;
static ARQRequest* __ARQRequestQueueTemp;
static ARQRequest* __ARQRequestTailTemp;
static ARQRequest* __ARQRequestPendingHi;
static ARQRequest* __ARQRequestPendingLo;
static ARQCallback __ARQCallbackHi;
static ARQCallback __ARQCallbackLo;
static u32 __ARQChunkSize;
static BOOL __ARQ_init_flag;
static std::recursive_mutex s_arqMutex;

void __ARQPopTaskQueueHi(void) {
    if (__ARQRequestQueueHi) {
        ARQRequest* req = __ARQRequestQueueHi;
        __ARQCallbackHi = req->callback;
        __ARQRequestPendingHi = req;
        __ARQRequestQueueHi = req->next;

        if (req->type == 0) {
            ARStartDMA(req->type, req->source, req->dest, req->length);
        } else {
            ARStartDMA(req->type, req->dest, req->source, req->length);
        }
    }
}

void __ARQServiceQueueLo(void) {
    if (__ARQRequestPendingLo == 0 && __ARQRequestQueueLo) {
        __ARQRequestPendingLo = __ARQRequestQueueLo;
        __ARQRequestQueueLo = __ARQRequestQueueLo->next;
    }

    if (__ARQRequestPendingLo) {
        u32 type = __ARQRequestPendingLo->type;
        uintptr_t source = __ARQRequestPendingLo->source;
        uintptr_t dest = __ARQRequestPendingLo->dest;

        if (__ARQRequestPendingLo->length <= __ARQChunkSize) {
            u32 length = __ARQRequestPendingLo->length;
            __ARQCallbackLo = __ARQRequestPendingLo->callback;
            __ARQRequestPendingLo->length = 0;

            if (type == 0) {
                ARStartDMA(type, source, dest, length);
            } else {
                ARStartDMA(type, dest, source, length);
            }
        } else {
            __ARQRequestPendingLo->length -= __ARQChunkSize;
            __ARQRequestPendingLo->source += __ARQChunkSize;
            __ARQRequestPendingLo->dest += __ARQChunkSize;

            if (type == 0) {
                ARStartDMA(type, source, dest, __ARQChunkSize);
            } else {
                ARStartDMA(type, dest, source, __ARQChunkSize);
            }
        }
    }
}

void __ARQCallbackHack(uintptr_t unused) { (void)unused; }

void __ARQInterruptServiceRoutine() {
    std::lock_guard<std::recursive_mutex> lock(s_arqMutex);
    if (__ARQCallbackHi) {
        ARQRequest* request = __ARQRequestPendingHi;
        ARQCallback callback = __ARQCallbackHi;
        __ARQRequestPendingHi = NULL;
        __ARQCallbackHi = NULL;
        callback((uintptr_t)request);
    } else if (__ARQCallbackLo) {
        ARQRequest* request = __ARQRequestPendingLo;
        ARQCallback callback = __ARQCallbackLo;
        __ARQRequestPendingLo = NULL;
        __ARQCallbackLo = NULL;
        callback((uintptr_t)request);
    }

    __ARQPopTaskQueueHi();

    if (__ARQRequestPendingHi == 0) {
        __ARQServiceQueueLo();
    }
}

void __ARQInitTempQueue(void) {
    __ARQRequestQueueTemp = NULL;
    __ARQRequestTailTemp = NULL;
}

void __ARQPushTempQueue(ARQRequest* task) {
    if (!__ARQRequestQueueTemp) {
        __ARQRequestQueueTemp = task;
        __ARQRequestTailTemp = task;
    } else {
        __ARQRequestTailTemp->next = task;
        __ARQRequestTailTemp = task;
    }
}

void ARQInit(void) {
    std::lock_guard<std::recursive_mutex> lock(s_arqMutex);
    if (__ARQ_init_flag != TRUE) {
        OSRegisterVersion(__ARQVersion);

        __ARQRequestQueueHi = __ARQRequestQueueLo = NULL;
        __ARQChunkSize = 0x1000;
        ARRegisterDMACallback(__ARQInterruptServiceRoutine);
        __ARQRequestPendingHi = NULL;
        __ARQRequestPendingLo = NULL;
        __ARQCallbackHi = NULL;
        __ARQCallbackLo = NULL;
        __ARQ_init_flag = TRUE;
    }
}

void ARQReset(void) {
    std::lock_guard<std::recursive_mutex> lock(s_arqMutex);
    __ARQ_init_flag = FALSE;
}

void ARQPostRequest(ARQRequest* request, u32 owner, u32 type, u32 priority, uintptr_t source, uintptr_t dest, u32 length, ARQCallback callback) {
    // Native interrupt flags do not serialize callers on different threads.
    std::lock_guard<std::recursive_mutex> lock(s_arqMutex);

    ASSERTLINE(437, request);
    ASSERTLINE(438, (type == ARQ_TYPE_MRAM_TO_ARAM) || (type == ARQ_TYPE_ARAM_TO_MRAM));
    ASSERTLINE(439, (priority == ARQ_PRIORITY_LOW) || (priority == ARQ_PRIORITY_HIGH));
    ASSERTLINE(442, (length % ARQ_DMA_ALIGNMENT) == 0);

    request->next = NULL;
    request->owner = owner;
    request->type = type;
    request->priority = priority;
    request->source = source;
    request->dest = dest;
    request->length = length;
    if (callback) {
        request->callback = callback;
    } else {
        request->callback = __ARQCallbackHack;
    }

    switch(priority) {
    case ARQ_PRIORITY_LOW:
        if (__ARQRequestQueueLo) {
            __ARQRequestTailLo->next = request;
        } else {
            __ARQRequestQueueLo = request;
        }
        __ARQRequestTailLo = request;
        break;
    case ARQ_PRIORITY_HIGH:
        if (__ARQRequestQueueHi) {
            __ARQRequestTailHi->next = request;
        } else {
            __ARQRequestQueueHi = request;
        }
        __ARQRequestTailHi = request;
        break;
    }

    if ((__ARQRequestPendingHi == 0) && ( __ARQRequestPendingLo == 0)) {
        __ARQPopTaskQueueHi();
        if ( __ARQRequestPendingHi == 0) {
            __ARQServiceQueueLo();
        }
    }

    while (__ARQRequestPendingHi || __ARQRequestPendingLo) {
        __ARQInterruptServiceRoutine();
    }

}

void ARQRemoveRequest(ARQRequest* request) {
    std::lock_guard<std::recursive_mutex> lock(s_arqMutex);
    ARQRequest* thisRequest;

    __ARQInitTempQueue();

    for (thisRequest = __ARQRequestQueueHi; thisRequest; thisRequest = thisRequest->next) {
        if (thisRequest != request) {
            __ARQPushTempQueue(thisRequest);
        }
    }

    __ARQRequestQueueHi = __ARQRequestQueueTemp;
    __ARQRequestTailHi = __ARQRequestTailTemp;
    __ARQInitTempQueue();

    for (thisRequest = __ARQRequestQueueLo; thisRequest; thisRequest = thisRequest->next) {
        if (thisRequest != request) {
            __ARQPushTempQueue(thisRequest);
        }
    }

    __ARQRequestQueueLo = __ARQRequestQueueTemp;
    __ARQRequestTailLo = __ARQRequestTailTemp;
}

void ARQRemoveOwnerRequest(u32 owner) {
    std::lock_guard<std::recursive_mutex> lock(s_arqMutex);
    ARQRequest* thisRequest;

    __ARQInitTempQueue();

    for (thisRequest = __ARQRequestQueueHi; thisRequest; thisRequest = thisRequest->next) {
        if (thisRequest->owner != owner) {
            __ARQPushTempQueue(thisRequest);
        }
    }

    __ARQRequestQueueHi = __ARQRequestQueueTemp;
    __ARQRequestTailHi = __ARQRequestTailTemp;
    __ARQInitTempQueue();

    for (thisRequest = __ARQRequestQueueLo; thisRequest; thisRequest = thisRequest->next) {
        if (thisRequest->owner != owner) {
            __ARQPushTempQueue(thisRequest);
        }
    }

    __ARQRequestQueueLo = __ARQRequestQueueTemp;
    __ARQRequestTailLo = __ARQRequestTailTemp;
}

void ARQFlushQueue(void) {
    std::lock_guard<std::recursive_mutex> lock(s_arqMutex);
    __ARQRequestQueueHi = NULL;
    __ARQRequestTailHi = NULL;
    __ARQRequestQueueLo = NULL;
    __ARQRequestTailLo = NULL;

}

void ARQSetChunkSize(u32 size) {
    std::lock_guard<std::recursive_mutex> lock(s_arqMutex);
    u32 i;

    i = size & 0x1F;
    if (i) {
        __ARQChunkSize = size + (0x20 - i);
        return;
    }
    __ARQChunkSize = size;
}

u32 ARQGetChunkSize(void) {
    std::lock_guard<std::recursive_mutex> lock(s_arqMutex);
    return __ARQChunkSize;
}

BOOL ARQCheckInit(void) {
    std::lock_guard<std::recursive_mutex> lock(s_arqMutex);
    return __ARQ_init_flag;
}
