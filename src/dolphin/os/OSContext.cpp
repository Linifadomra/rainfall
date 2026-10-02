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

u32 __OSFpscrEnableBits = 0xF8;

void OSFillFPUContext(OSContext* context)
{
}

u32 OSGetStackPointer(void)
{
    return 0;
}