#include <string.h>
#include <stdlib.h>

#include <dolphin/ar.h>
#include <dolphin/os.h>
#include <dolphin/hw_regs.h>
#include <dolphin/gx/GXPriv.h>
#include <dolphin/arq.h>

#include "__ar.h"

#if DEBUG
const char* __ARVersion = "<< Dolphin SDK - AR\tdebug build: Apr  5 2004 03:56:19 (0x2301) >>";
#else
const char* __ARVersion = "<< Dolphin SDK - AR\trelease build: Apr  5 2004 04:15:03 (0x2301) >>";
#endif

#define ARAM_SIZE 0x1000000
#define ARAM_USER_BASE 0x4000

static void (*__AR_Callback)();
static u32 __AR_Size;
static u32 __AR_InternalSize;
static u32 __AR_ExpansionSize;
static u32 __AR_StackPointer;
static u32 __AR_FreeBlocks;
static u32*  __AR_BlockLength;
static BOOL __AR_init_flag;

static BOOL s_inCallback = FALSE;
static BOOL s_callbackPending = FALSE;

// prototypes
static void __ARHandler(__OSInterrupt exception, OSContext* context);
static void __ARWaitForDMA(void);
static void __ARWriteDMA(uintptr_t mmem_addr, uintptr_t aram_addr, u32 length);
static void __ARReadDMA(uintptr_t mmem_addr, uintptr_t aram_addr, u32 length);
static void __ARChecksize(void);
static void __ARClearArea(u32 start_addr, u32 length);

ARCallback ARRegisterDMACallback(ARCallback callback) {
    ARCallback old_callback;
    BOOL old;

    old_callback = __AR_Callback;
    old = OSDisableInterrupts();
    __AR_Callback = callback;
    OSRestoreInterrupts(old);
    return old_callback;
}

static u8* s_aramBuffer = NULL;
static u32 s_aramAllocOfs = ARAM_USER_BASE;

u32 ARGetDMAStatus(void) { return 0; }
void ARStartDMA(u32 type, uintptr_t mainmem_addr, uintptr_t aram_addr, u32 length) {
    if (type == 0) {
        __ARWriteDMA(mainmem_addr, aram_addr, length);
    } else {
        __ARReadDMA(mainmem_addr, aram_addr, length);
    }

    if (__AR_Callback) {
        if (s_inCallback) {
            s_callbackPending = TRUE;
            return;
        }

        s_inCallback = TRUE;
        __AR_Callback();
        while (s_callbackPending) {
            s_callbackPending = FALSE;
            __AR_Callback();
        }
        s_inCallback = FALSE;
    }
}
u32 ARAlloc(u32 length) {
    u32 addr = s_aramAllocOfs;
    s_aramAllocOfs += (length + 31) & ~31u;
    return addr;
}
u32 ARFree(u32* length) { (void)length; return 0; }

BOOL ARCheckInit(void) {
    return __AR_init_flag;
}

void ARReset(void) {
    __AR_init_flag = FALSE;
}

void ARSetSize(void) {
#if DEBUG
    OSReport("ARSetSize(): I don't do anything anymore!\n");
#endif
}

u32 ARGetBaseAddress(void) { return ARAM_USER_BASE; }
void* ARGetBasePointer(void) { return s_aramBuffer; }
u32 ARGetSize(void) { return ARAM_SIZE; }

u32 ARGetInternalSize(void) {
    return __AR_InternalSize;
}

void ARClear(u32 flag) {
    switch (flag) {
    case 0:
        if (__AR_InternalSize != 0) {
            __ARClearArea(0, __AR_InternalSize);
        }
        return;
    case 1:
        if (__AR_InternalSize != 0) {
            __ARClearArea(0x4000, __AR_InternalSize - 0x4000);
        }
        break;
    case 2:
        if (__AR_InternalSize != 0 && __AR_ExpansionSize != 0) {
            __ARClearArea(__AR_InternalSize, __AR_ExpansionSize);
        }
        break;
    default:
        ASSERTMSGLINE(774, 0, "ARClear(): Unknown flag.\n");
        break;
    }
}

static void __ARHandler(__OSInterrupt exception, OSContext* context) {
    (void)exception;
    (void)context;
}

void __ARClearInterrupt(void) {}

u16 __ARGetInterruptStatus(void) {
    return 0;
}

static void __ARWaitForDMA(void) {}

static void __ARWriteDMA(uintptr_t mmem_addr, uintptr_t aram_addr, u32 length) {
    memcpy(s_aramBuffer + aram_addr, (void*)mmem_addr, length);
}

static void __ARReadDMA(uintptr_t mmem_addr, uintptr_t aram_addr, u32 length) {
    memcpy((void*)mmem_addr, s_aramBuffer + aram_addr, length);
}

u32 ARInit(u32* stack_index_addr, u32 num_entries) {
    BOOL old = OSDisableInterrupts();
    if (__AR_init_flag == TRUE) {
        OSRestoreInterrupts(old);
        return ARAM_USER_BASE;
    }

    __AR_Callback = NULL;
    __AR_StackPointer = ARAM_USER_BASE;
    __AR_FreeBlocks = num_entries;
    __AR_BlockLength = stack_index_addr;

    if (s_aramBuffer == NULL) {
        s_aramBuffer = (u8*)calloc(1, ARAM_SIZE);
    } else {
        memset(s_aramBuffer, 0, ARAM_SIZE);
    }
    ASSERTMSGLINE(0, s_aramBuffer != NULL, "Failed to allocate ARAM buffer\n");
    if (s_aramBuffer == NULL) {
        OSRestoreInterrupts(old);
        return 0;
    }

    s_aramAllocOfs = ARAM_USER_BASE;
    __ARChecksize();
    __AR_init_flag = TRUE;
    OSRestoreInterrupts(old);
    return __AR_StackPointer;
}

static void __ARClearArea(u32 start_addr, u32 length) {
    u8 zero_buffer[2079];
    u8* ptr;
    u32 curr_addr;
    u32 curr_len;
    u32 end_addr;
    u32 remainder;

    ASSERTMSGLINE(0x529, !(start_addr & 0x1F), "__ARClearArea(): Destination address not 32-byte aligned.\n");
    ASSERTMSGLINE(0x52A, !(length & 0x1F), "__ARClearArea(): Length not multiple of 32 bytes.\n");

    ptr = (u8*)(OSRoundUp32B((uintptr_t)(zero_buffer)));

    memset(ptr, 0, 0x800);
    DCFlushRange(ptr, 0x800);

    curr_addr = start_addr;
    end_addr = start_addr + length;

    while (curr_addr < end_addr) {
        remainder = end_addr - curr_addr;
        curr_len = OSRoundUp32B(remainder < 0x800 ? remainder : 0x800);
        __ARWriteDMA((uintptr_t)ptr, curr_addr, curr_len);
        curr_addr += curr_len;
    }
}

static void __ARChecksize(void) {
    __AR_InternalSize = ARAM_SIZE;
    __AR_ExpansionSize = 0;
    __AR_Size = ARAM_SIZE;
}
