/**
 * @file module.cpp
 * @brief Rainfall dynamic-module management.
 */

#include "rainfall/dyn/module.hpp"

#include <cassert>
#include <unordered_map>

namespace rainfall::module {

namespace {

ModuleBackend* g_backend = nullptr;
Handle* g_handleListHead = nullptr;
std::unordered_map<OSModuleID, Handle*> g_handles;

} // namespace

void SetModuleBackend(ModuleBackend* backend)
{
    g_backend = backend;
}

ModuleBackend& GetModuleBackend()
{
    assert(g_backend && "rainfall::module backend not set");
    return *g_backend;
}

void EnqueueHandle(Handle* handle)
{
    handle->next = g_handleListHead;
    handle->prev = nullptr;

    if (g_handleListHead) {
        g_handleListHead->prev = handle;
    }

    g_handleListHead = handle;
}

void DequeueHandle(Handle* handle)
{
    if (handle->prev) {
        handle->prev->next = handle->next;
    } else {
        g_handleListHead = handle->next;
    }

    if (handle->next) {
        handle->next->prev = handle->prev;
    }

    handle->next = nullptr;
    handle->prev = nullptr;
}

Handle* FindHandle(OSModuleInfo* module)
{
    if (!module) {
        return nullptr;
    }

    auto it = g_handles.find(module->id);

    if (it == g_handles.end()) {
        return nullptr;
    }

    return it->second;
}

Result SearchHandle(
    void* ptr,
    Handle** outHandle,
    size_t* offsetOut
)
{
    if (!ptr || !outHandle) {
        return Result::NotFound;
    }

    for (Handle* handle = g_handleListHead;
         handle != nullptr;
         handle = handle->next)
    {
        if (!handle->baseAddress || handle->size == 0) {
            continue;
        }

        uintptr_t base =
            reinterpret_cast<uintptr_t>(handle->baseAddress);

        uintptr_t address =
            reinterpret_cast<uintptr_t>(ptr);

        if (address >= base && address < base + handle->size) {
            *outHandle = handle;

            if (offsetOut) {
                *offsetOut = address - base;
            }

            return Result::Ok;
        }
    }

    return Result::NotFound;
}

void registerHandle(OSModuleInfo *module, Handle *handle) {
    g_handles[module->id] = handle;
}

void unregisterHandle(OSModuleInfo *module) {
    g_handles.erase(module->id);
}

} // namespace rainfall::module
