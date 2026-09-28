#ifndef VIFUNCS_H
#define VIFUNCS_H

#include "dolphin/vi/vifuncs.h"
#include "revolution/types.h"
#include "revolution/gx/GXStruct.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum _VITimeToDIM { VI_DM_DEFAULT = 0, VI_DM_10M, VI_DM_15M } VITimeToDIM;

BOOL VIEnableDimming(BOOL);
u32 VIGetDimmingCount(void);
BOOL VIResetDimmingCount();

#ifdef __cplusplus
}
#endif

#endif // VIFUNCS_H
