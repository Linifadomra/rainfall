#include "__card.hpp"

namespace internal = rainfall::card::internal;

s32 CARDOpen(s32 chan, const char* fileName, CARDFileInfo* fileInfo) {
    return internal::open(chan, fileName, fileInfo);
}

s32 CARDFastOpen(s32 chan, s32 fileNo, CARDFileInfo* fileInfo) {
    return internal::fastOpen(chan, fileNo, fileInfo);
}

s32 CARDClose(CARDFileInfo* fileInfo) {
    return internal::close(fileInfo);
}

s32 CARDRead(CARDFileInfo* fileInfo, void* buf, s32 length, s32 offset) {
    return internal::read(fileInfo, buf, length, offset);
}

s32 CARDReadAsync(CARDFileInfo* fileInfo, void* buf, s32 length, s32 offset, CARDCallback callback) {
    const s32 chan = fileInfo ? fileInfo->chan : -1;
    return internal::invokeAsync(chan, CARDRead(fileInfo, buf, length, offset), callback);
}
