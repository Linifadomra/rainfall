#pragma once

#include <dolphin/types.h>

#include <string>
#include <utility>
#include <vector>

namespace rainfall {

struct DvdFileHook {
    bool (*exists)(const char* path);
    bool (*openFile)(const char* path, void** outHandle, u32* outLength);
    s32 (*readFile)(void* handle, void* buffer, s32 length, s32 offset);
    void (*closeFile)(void* handle);
    bool (*listDir)(const char* dirName, std::vector<std::pair<std::string, bool>>& outEntries);
};

void setDvdFileHook(const DvdFileHook* hook);
const DvdFileHook* getDvdFileHook();

} // namespace rainfall
