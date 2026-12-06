#include "rainfall/dyn/module_c.h"
#include "rainfall/dyn/module.hpp"

namespace rainfall::module {
using namespace rainfall::module;
} // namespace rainfall::module




namespace rainfall::module {
rfModuleHandle findModuleHandle(OSModuleInfo *module)
{
    return static_cast<rfModuleHandle>(FindHandle(module));
}

void *handleGetProlog(rfModuleHandle handle)
{
    if (!handle) {
        return nullptr;
    }
    return static_cast<Handle *>(handle)->prolog;
}

void *handleGetEpilog(rfModuleHandle handle)
{
    if (!handle) {
        return nullptr;
    }
    return static_cast<Handle *>(handle)->epilog;
}

u32 handleGetBssSize(rfModuleHandle handle)
{
    if (!handle) {
        return 0;
    }
    return static_cast<u32>(static_cast<Handle *>(handle)->size);
}
} // namespace rainfall::module


