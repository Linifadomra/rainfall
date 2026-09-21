#ifndef _DOLPHIN_ARQ
#define _DOLPHIN_ARQ

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ARQ_TYPE_MRAM_TO_ARAM 0x00
#define ARQ_TYPE_ARAM_TO_MRAM 0x01

#define ARQ_PRIORITY_LOW  0x00
#define ARQ_PRIORITY_HIGH 0x01

#define ARQ_DMA_ALIGNMENT 0x20

typedef void (*ARQCallback)(uintptr_t arg);

typedef struct ARQRequest {
    struct ARQRequest* next;
    u32 owner;
    u32 type;
    u32 priority;
    uintptr_t source;
    uintptr_t dest;
    u32 length;
    ARQCallback callback;
} ARQRequest;

void ARQInit(void);
void ARQReset(void);
BOOL ARQCheckInit(void);
void ARQPostRequest(ARQRequest* request, u32 owner, u32 type, u32 priority, uintptr_t source, uintptr_t dest, u32 length, ARQCallback callback);
void ARQRemoveRequest(ARQRequest* request);
void ARQRemoveOwnerRequest(u32 owner);
void ARQFlushQueue(void);
void ARQSetChunkSize(u32 size);
u32 ARQGetChunkSize(void);

#ifdef __cplusplus
}
#endif

#endif // _DOLPHIN_ARQ
