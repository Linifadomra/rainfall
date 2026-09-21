#include "rainfall/dyn/module_c.h"
#include "rainfall/dyn/module.hpp"

using namespace rainfall::module;

extern "C" {

rfModuleHandle rfFindModuleHandle(OSModuleInfo *module)
{
    return static_cast<rfModuleHandle>(FindHandle(module));
}

void *rfHandleGetProlog(rfModuleHandle handle)
{
    if (!handle) {
        return NULL;
    }
    return static_cast<Handle *>(handle)->prolog;
}

void *rfHandleGetEpilog(rfModuleHandle handle)
{
    if (!handle) {
        return NULL;
    }
    return static_cast<Handle *>(handle)->epilog;
}

u32 rfHandleGetBssSize(rfModuleHandle handle)
{
    if (!handle) {
        return 0;
    }
    return static_cast<u32>(static_cast<Handle *>(handle)->size);
}

} // extern "C"
