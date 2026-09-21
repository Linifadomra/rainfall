#ifndef RAINFALL_DYN_MODULE_C_H
#define RAINFALL_DYN_MODULE_C_H

#include "dolphin/os/OSModule.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void *rfModuleHandle;

rfModuleHandle rfFindModuleHandle(OSModuleInfo *module);

void  *rfHandleGetProlog(rfModuleHandle handle);
void  *rfHandleGetEpilog(rfModuleHandle handle);
u32    rfHandleGetBssSize(rfModuleHandle handle);

#ifdef __cplusplus
}
#endif

#endif
