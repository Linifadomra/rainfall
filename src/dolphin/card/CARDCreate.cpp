#include "__card.hpp"

namespace internal = rainfall::card::internal;

s32 CARDCreate(s32 chan, const char* fileName, u32 size, CARDFileInfo* fileInfo) {
    return internal::create(chan, fileName, size, fileInfo);
}

s32 CARDCreateAsync(s32 chan, const char* fileName, u32 size, CARDFileInfo* fileInfo, CARDCallback callback) {
    return internal::invokeAsync(chan, CARDCreate(chan, fileName, size, fileInfo), callback);
}
