#include "__card.hpp"

namespace internal = rainfall::card::internal;

s32 CARDCheckEx(s32 chan, s32* xferBytes) {
    return internal::checkEx(chan, xferBytes);
}

s32 CARDCheckExAsync(s32 chan, s32* xferBytes, CARDCallback callback) {
    return internal::invokeAsync(chan, CARDCheckEx(chan, xferBytes), callback);
}

s32 CARDCheck(s32 chan) {
    return CARDCheckEx(chan, nullptr);
}

s32 CARDCheckAsync(s32 chan, CARDCallback callback) {
    return CARDCheckExAsync(chan, nullptr, callback);
}
