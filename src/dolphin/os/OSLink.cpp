#include "dolphin/os/OSModule.h"
#include "rainfall/dyn/module.hpp"

using namespace rainfall::module;

extern "C" {
const void* __OSStringTable = nullptr;
}

void OSSetStringTable(const void* stringTable)
{
    __OSStringTable = stringTable;
}

static const char* NameFromModule(OSModuleInfo* module)
{
    return reinterpret_cast<const char*>(module->nameOffset);
}

BOOL OSLink(OSModuleInfo* newModule, void* bss)
{
    (void)bss;

    Handle* handle = new Handle();
    handle->id = newModule->id;

    Result r = GetModuleBackend().load(
        NameFromModule(newModule),
        *handle
    );

    if (r != Result::Ok) {
        delete handle;
        return FALSE;
    }

    EnqueueHandle(handle);
    registerHandle(newModule, handle);

    OSNotifyLink();

    return TRUE;
}

#if (3 <= OS_MODULE_VERSION)
BOOL OSLinkFixed(OSModuleInfo* newModule, void* bss)
{
    return OSLink(newModule, bss);
}
#endif

BOOL OSUnlink(OSModuleInfo* oldModule)
{
    Handle* handle = FindHandle(oldModule);

    if (!handle) {
        return FALSE;
    }

    OSNotifyUnlink();

    if (handle->epilog) {
        reinterpret_cast<void (*)()>(handle->epilog)();
    }

    Result r = GetModuleBackend().unload(*handle);

    DequeueHandle(handle);
    unregisterHandle(oldModule);

    delete handle;

    return r == Result::Ok ? TRUE : FALSE;
}

OSModuleInfo* OSSearchModule(
    void* ptr,
    u32* section,
    u32* offset
)
{
    (void)section;

    Handle* handle = nullptr;
    size_t offsetOut = 0;

    Result r = SearchHandle(
        ptr,
        &handle,
        &offsetOut
    );

    if (r != Result::Ok) {
        return nullptr;
    }

    if (offset) {
        *offset = static_cast<u32>(offsetOut);
    }

    return nullptr;
}

void OSNotifyLink(void) {}

void OSNotifyUnlink(void) {}
