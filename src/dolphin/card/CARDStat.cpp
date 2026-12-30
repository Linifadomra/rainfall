#include "__card.hpp"

namespace internal = rainfall::card::internal;

s32 CARDGetStatus(s32 chan, s32 fileNo, CARDStat* stat) {
    return internal::getStatus(chan, fileNo, stat);
}

s32 CARDSetStatus(s32 chan, s32 fileNo, CARDStat* stat) {
    return internal::setStatus(chan, fileNo, stat);
}

s32 CARDSetStatusAsync(s32 chan, s32 fileNo, CARDStat* stat, CARDCallback callback) {
    return internal::invokeAsync(chan, CARDSetStatus(chan, fileNo, stat), callback);
}

s32 __CARDGetStatusEx(s32 chan, s32 fileNo, CARDDir* dir) {
    return internal::getStatusEx(chan, fileNo, dir);
}

s32 __CARDSetStatusEx(s32 chan, s32 fileNo, CARDDir* dir) {
    return internal::setStatusEx(chan, fileNo, dir);
}

s32 CARDGetAttributes(s32 chan, s32 fileNo, u8* attr) {
    return internal::getAttributes(chan, fileNo, attr);
}

s32 CARDSetAttributes(s32 chan, s32 fileNo, u8 attr) {
    return internal::setAttributes(chan, fileNo, attr);
}

s32 CARDSetAttributesAsync(s32 chan, s32 fileNo, u8 attr, CARDCallback callback) {
    return internal::invokeAsync(chan, CARDSetAttributes(chan, fileNo, attr), callback);
}
