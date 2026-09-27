#ifndef DOLPHIN_VI_H
#define DOLPHIN_VI_H

#include "dolphin/types.h"
#include "dolphin/gx/GXStruct.h"
#include "dolphin/vi/vifuncs.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VI_NTSC     0
#define VI_PAL      1
#define VI_MPAL     2
#define VI_DEBUG    3
#define VI_DEBUG_PAL 4
#define VI_EURGB60  5

typedef void (*VIRetraceCallback)(u32 retraceCount);

#define VIPadFrameBufferWidth(width) ((u16) (((u16) (width) + 15) & ~15))

#ifdef __cplusplus
}
#endif

#endif
