#pragma once

#include "dolphin/os/OSModule.h"
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace rainfall::module {

using u32 = uint32_t;
using s32 = int32_t;

enum class Result : s32 {
    Ok = 0,
    NotFound,
    LoadFailed,
    SymbolNotFound,
    NotImplemented,
};

struct Handle {
    u32 id = 0;

    void* nativeHandle = nullptr;
    void* baseAddress = nullptr;
    size_t size = 0;

    void* prolog = nullptr;
    void* epilog = nullptr;

    Handle* next = nullptr;
    Handle* prev = nullptr;
};

class ModuleBackend {
public:
    virtual ~ModuleBackend() = default;

    virtual Result load(std::string_view name, Handle& handle) = 0;
    virtual Result unload(Handle& handle) = 0;
    virtual void* findSymbol(
        const Handle& handle,
        std::string_view symbol
    ) = 0;
};

void SetModuleBackend(ModuleBackend* backend);
ModuleBackend& GetModuleBackend();

void EnqueueHandle(Handle* handle);
void DequeueHandle(Handle* handle);

Result SearchHandle(
    void* ptr,
    Handle** outHandle,
    size_t* offsetOut
);

Handle* FindHandle(OSModuleInfo* module);

void RegisterHandle(OSModuleInfo* module, Handle* handle); 
void UnregisterHandle(OSModuleInfo* module);

} // namespace rainfall::module
