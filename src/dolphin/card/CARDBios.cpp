#include "__card.hpp"

namespace internal = rainfall::card::internal;

s32 CARDGetResultCode(s32 chan) {
    return internal::getResultCode(chan);
}

s32 CARDFreeBlocks(s32 chan, s32* byteNotUsed, s32* filesNotUsed) {
    return internal::freeBlocks(chan, byteNotUsed, filesNotUsed);
}

s32 CARDGetEncoding(s32 chan, u16* encode) {
    return internal::getEncoding(chan, encode);
}

s32 CARDGetMemSize(s32 chan, u16* size) {
    return internal::getMemSize(chan, size);
}

s32 CARDGetSectorSize(s32 chan, u32* size) {
    return internal::getSectorSize(chan, size);
}

s32 CARDGetXferredBytes(s32 chan) {
    return internal::getXferredBytes(chan);
}

s32 CARDCancel(CARDFileInfo* fileInfo) {
    return internal::cancel(fileInfo);
}

BOOL CARDGetFastMode(void) {
    return internal::getFastMode();
}

BOOL CARDSetFastMode(BOOL enable) {
    return internal::setFastMode(enable);
}

s32 CARDGetCurrentMode(s32 chan, u32* mode) {
    return internal::getCurrentMode(chan, mode);
}

s32 CARDFormat(s32 chan) {
    return internal::format(chan);
}

s32 CARDFormatAsync(s32 chan, CARDCallback callback) {
    return internal::invokeAsync(chan, CARDFormat(chan), callback);
}
