#include <dolphin/hw_regs.h>
#include <dolphin/dolphin.h>
#include <dolphin/os.h>
#include <dolphin/dvd.h>

#define TRUNC(n, a) (((u32)(n)) & ~((a)-1))
#define ROUND(n, a) (((u32)(n) + (a)-1) & ~((a)-1))

static BOOL OnReset(BOOL final);

static OSResetFunctionInfo ResetFunctionInfo = {
    OnReset,
    0x7F,
    NULL,
    NULL
};

u32 OSGetPhysicalMemSize(void) {
    return __OSPhysicalMemSize;
}

u32 OSGetConsoleSimulatedMemSize(void) {
    return __OSSimulatedMemSize;
}

static BOOL OnReset(BOOL final) {
    (void)final;
    return TRUE;
}

static void MEMInterruptHandler(__OSInterrupt interrupt, OSContext* context) {
    (void)interrupt;
    (void)context;
}

void OSProtectRange(u32 chan, void* addr, u32 nBytes, u32 control) {
    (void)chan;
    (void)addr;
    (void)nBytes;
    (void)control;
}

void __OSInitMemoryProtection(void) {}
