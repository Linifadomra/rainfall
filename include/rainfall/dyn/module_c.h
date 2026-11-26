#ifndef RAINFALL_DYN_MODULE_C_H
#define RAINFALL_DYN_MODULE_C_H

#include "dolphin/os/OSModule.h"
#include <stddef.h>

typedef void *rfModuleHandle;

namespace rainfall::module {

rfModuleHandle findModuleHandle(OSModuleInfo *module);

void  *handleGetProlog(rfModuleHandle handle);
void  *handleGetEpilog(rfModuleHandle handle);
u32    handleGetBssSize(rfModuleHandle handle);

} // namespace rainfall::module

#endif
