#pragma once

#include <dolphin/card.h>

namespace rainfall::card::internal {

inline s32 invokeAsync(s32 chan, s32 res, CARDCallback callback) {
    if (res == CARD_RESULT_READY && callback)
        callback(chan, res);
    return res;
}

void init();
s32 mount(s32 chan, CARDCallback detachCallback);
s32 unmount(s32 chan);
s32 probeEx(s32 chan, s32* memSize, s32* sectorSize);
s32 checkEx(s32 chan, s32* xferBytes);
s32 format(s32 chan);
s32 freeBlocks(s32 chan, s32* byteNotUsed, s32* filesNotUsed);
s32 getSerialNo(s32 chan, u64* serialNo);
s32 getMemSize(s32 chan, u16* size);
s32 getSectorSize(s32 chan, u32* size);
s32 open(s32 chan, const char* fileName, CARDFileInfo* fileInfo);
s32 fastOpen(s32 chan, s32 fileNo, CARDFileInfo* fileInfo);
s32 close(CARDFileInfo* fileInfo);
s32 create(s32 chan, const char* fileName, u32 size, CARDFileInfo* fileInfo);
s32 remove(s32 chan, const char* fileName);
s32 fastDelete(s32 chan, s32 fileNo);
s32 read(CARDFileInfo* fileInfo, void* buf, s32 length, s32 offset);
s32 write(CARDFileInfo* fileInfo, const void* buf, s32 length, s32 offset);
s32 rename(s32 chan, const char* oldName, const char* newName);
s32 getStatus(s32 chan, s32 fileNo, CARDStat* stat);
s32 setStatus(s32 chan, s32 fileNo, CARDStat* stat);
s32 getStatusEx(s32 chan, s32 fileNo, CARDDir* dir);
s32 setStatusEx(s32 chan, s32 fileNo, const CARDDir* dir);
s32 getAttributes(s32 chan, s32 fileNo, u8* attr);
s32 setAttributes(s32 chan, s32 fileNo, u8 attr);
s32 cancel(CARDFileInfo* fileInfo);
s32 getResultCode(s32 chan);
s32 getXferredBytes(s32 chan);
s32 getEncoding(s32 chan, u16* encode);
s32 getCurrentMode(s32 chan, u32* mode);
BOOL getFastMode();
BOOL setFastMode(BOOL enable);

} // namespace rainfall::card::internal
