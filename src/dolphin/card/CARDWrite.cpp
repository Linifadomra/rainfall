#include "__card.hpp"

namespace internal = rainfall::card::internal;

s32 CARDWrite(CARDFileInfo* fileInfo, const void* buf, s32 length, s32 offset) {
    return internal::write(fileInfo, buf, length, offset);
}

s32 CARDWriteAsync(CARDFileInfo* fileInfo, const void* buf, s32 length, s32 offset, CARDCallback callback) {
    const s32 chan = fileInfo ? fileInfo->chan : -1;
    return internal::invokeAsync(chan, CARDWrite(fileInfo, buf, length, offset), callback);
}

s32 CARDRename(s32 chan, const char* oldName, const char* newName) {
    return internal::rename(chan, oldName, newName);
}

s32 CARDRenameAsync(s32 chan, const char* oldName, const char* newName, CARDCallback callback) {
    return internal::invokeAsync(chan, CARDRename(chan, oldName, newName), callback);
}
