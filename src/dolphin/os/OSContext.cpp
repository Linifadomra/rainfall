#include <dolphin/dolphin.h>
#include <dolphin/os.h>
#include <string.h>

static OSContext* __OSCurrentContext;

OSContext* OSGetCurrentContext(void)
{
    return __OSCurrentContext;
}

void OSSetCurrentContext(OSContext* context)
{
    __OSCurrentContext = context;
}

void OSClearContext(OSContext* context)
{
    memset(context, 0, sizeof(*context));
}

void OSLoadContext(OSContext* context) {}

void OSFillFPUContext(OSContext* context)
{
    (void)context;
}

u32 OSGetStackPointer(void)
{
    volatile u32 dummy = 0;
    return (u32)(uintptr_t)&dummy;
}