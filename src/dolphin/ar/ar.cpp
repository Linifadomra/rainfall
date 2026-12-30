#include <atomic>
#include <mutex>
#include <new>
#include <stdlib.h>
#include <string.h>

#include <dolphin/ar.h>
#include <dolphin/arq.h>
#include <dolphin/gx/GXPriv.h>
#include <dolphin/hw_regs.h>
#include <dolphin/os.h>

#include "__ar.h"

#if DEBUG
const char* __ARVersion = "<< Dolphin SDK - AR\tdebug build: Apr  5 2004 03:56:19 (0x2301) >>";
#else
const char* __ARVersion = "<< Dolphin SDK - AR\trelease build: Apr  5 2004 04:15:03 (0x2301) >>";
#endif

#define ARAM_SIZE 0x1000000
#define ARAM_USER_BASE 0x4000

namespace {

// Placement-new immortal mutex avoids static destruction races at process exit
// and does not invoke global operator new overrides.
std::mutex& getArMutex() {
    alignas(std::mutex) static unsigned char storage[sizeof(std::mutex)];
    static std::mutex* mutex = new (storage) std::mutex();
    return *mutex;
}

thread_local bool s_inCallback = false;
thread_local bool s_callbackPending = false;

struct CallbackScope {
    CallbackScope() { s_inCallback = true; }
    ~CallbackScope() {
        s_inCallback = false;
        s_callbackPending = false;
    }
};

} // namespace

static std::atomic<ARCallback> __AR_Callback{nullptr};
static std::atomic<u32> __AR_Size{0};
static std::atomic<u32> __AR_InternalSize{0};
static std::atomic<u32> __AR_ExpansionSize{0};
static std::atomic<u32> __AR_StackPointer{0};
static std::atomic<u32> __AR_FreeBlocks{0};
static std::atomic<u32*> __AR_BlockLength{nullptr};
static std::atomic<BOOL> __AR_init_flag{FALSE};

static std::atomic<u8*> s_aramBuffer{nullptr};
static std::atomic<u32> s_aramAllocOfs{ARAM_USER_BASE};

// prototypes
static void __ARWriteDMA(uintptr_t mmem_addr, uintptr_t aram_addr, u32 length);
static void __ARReadDMA(uintptr_t mmem_addr, uintptr_t aram_addr, u32 length);
static void __ARChecksize(void);
static void __ARClearArea(u32 start_addr, u32 length);

ARCallback ARRegisterDMACallback(ARCallback callback) {
    return __AR_Callback.exchange(callback, std::memory_order_acq_rel);
}

u32 ARGetDMAStatus(void) { return 0; }

void ARStartDMA(u32 type, uintptr_t mainmem_addr, uintptr_t aram_addr, u32 length) {
    if (type == 0) {
        __ARWriteDMA(mainmem_addr, aram_addr, length);
    } else {
        __ARReadDMA(mainmem_addr, aram_addr, length);
    }

    ARCallback callback = __AR_Callback.load(std::memory_order_acquire);
    if (callback) {
        if (s_inCallback) {
            s_callbackPending = true;
            return;
        }

        CallbackScope scope;
        callback();
        while (s_callbackPending) {
            s_callbackPending = false;
            ARCallback pendingCallback = __AR_Callback.load(std::memory_order_acquire);
            if (pendingCallback) {
                pendingCallback();
            }
        }
    }
}

u32 ARAlloc(u32 length) {
    const u32 aligned = (length + 31u) & ~31u;
    return s_aramAllocOfs.fetch_add(aligned, std::memory_order_acq_rel);
}

u32 ARFree(u32* length) {
    (void)length;
    return 0;
}

BOOL ARCheckInit(void) {
    return __AR_init_flag.load(std::memory_order_acquire);
}

void ARReset(void) {
    std::lock_guard<std::mutex> lock(getArMutex());
    __AR_init_flag.store(FALSE, std::memory_order_release);
}

void ARSetSize(void) {
#if DEBUG
    OSReport("ARSetSize(): I don't do anything anymore!\n");
#endif
}

u32 ARGetBaseAddress(void) { return ARAM_USER_BASE; }
void* ARGetBasePointer(void) { return s_aramBuffer.load(std::memory_order_acquire); }
u32 ARGetSize(void) { return ARAM_SIZE; }

u32 ARGetInternalSize(void) {
    return __AR_InternalSize.load(std::memory_order_acquire);
}

void ARClear(u32 flag) {
    const u32 internalSize = __AR_InternalSize.load(std::memory_order_acquire);
    const u32 expansionSize = __AR_ExpansionSize.load(std::memory_order_acquire);
    switch (flag) {
    case 0:
        if (internalSize != 0) {
            __ARClearArea(0, internalSize);
        }
        return;
    case 1:
        if (internalSize != 0) {
            __ARClearArea(0x4000, internalSize - 0x4000);
        }
        break;
    case 2:
        if (internalSize != 0 && expansionSize != 0) {
            __ARClearArea(internalSize, expansionSize);
        }
        break;
    default:
        ASSERTMSGLINE(774, 0, "ARClear(): Unknown flag.\n");
        break;
    }
}

void __ARClearInterrupt(void) {}

u16 __ARGetInterruptStatus(void) {
    return 0;
}

static void __ARWriteDMA(uintptr_t mmem_addr, uintptr_t aram_addr, u32 length) {
    u8* aram = s_aramBuffer.load(std::memory_order_acquire);
    if (!aram || length == 0) {
        return;
    }
    memcpy(aram + aram_addr, reinterpret_cast<const void*>(mmem_addr), length);
}

static void __ARReadDMA(uintptr_t mmem_addr, uintptr_t aram_addr, u32 length) {
    u8* aram = s_aramBuffer.load(std::memory_order_acquire);
    if (!aram || length == 0) {
        return;
    }
    memcpy(reinterpret_cast<void*>(mmem_addr), aram + aram_addr, length);
}

u32 ARInit(u32* stack_index_addr, u32 num_entries) {
    std::lock_guard<std::mutex> lock(getArMutex());
    if (__AR_init_flag.load(std::memory_order_acquire) == TRUE) {
        return ARAM_USER_BASE;
    }

    __AR_Callback.store(nullptr, std::memory_order_release);
    __AR_StackPointer.store(ARAM_USER_BASE, std::memory_order_relaxed);
    __AR_FreeBlocks.store(num_entries, std::memory_order_relaxed);
    __AR_BlockLength.store(stack_index_addr, std::memory_order_relaxed);

    u8* aram = s_aramBuffer.load(std::memory_order_relaxed);
    if (aram == nullptr) {
        aram = static_cast<u8*>(calloc(1, ARAM_SIZE));
        ASSERTMSGLINE(0, aram != nullptr, "Failed to allocate ARAM buffer\n");
        if (aram == nullptr) {
            return 0;
        }
        s_aramBuffer.store(aram, std::memory_order_release);
    } else {
        memset(aram, 0, ARAM_SIZE);
    }

    s_aramAllocOfs.store(ARAM_USER_BASE, std::memory_order_release);
    __ARChecksize();
    __AR_init_flag.store(TRUE, std::memory_order_release);
    return ARAM_USER_BASE;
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

    ptr = reinterpret_cast<u8*>(OSRoundUp32B(reinterpret_cast<uintptr_t>(zero_buffer)));

    memset(ptr, 0, 0x800);
    DCFlushRange(ptr, 0x800);

    curr_addr = start_addr;
    end_addr = start_addr + length;

    while (curr_addr < end_addr) {
        remainder = end_addr - curr_addr;
        curr_len = OSRoundUp32B(remainder < 0x800 ? remainder : 0x800);
        __ARWriteDMA(reinterpret_cast<uintptr_t>(ptr), curr_addr, curr_len);
        curr_addr += curr_len;
    }
}

static void __ARChecksize(void) {
    __AR_InternalSize.store(ARAM_SIZE, std::memory_order_release);
    __AR_ExpansionSize.store(0, std::memory_order_release);
    __AR_Size.store(ARAM_SIZE, std::memory_order_release);
}
