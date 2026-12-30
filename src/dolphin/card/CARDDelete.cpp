#include "__card.hpp"

namespace internal = rainfall::card::internal;

s32 CARDDelete(s32 chan, const char* fileName) {
    return internal::remove(chan, fileName);
}

s32 CARDDeleteAsync(s32 chan, const char* fileName, CARDCallback callback) {
    return internal::invokeAsync(chan, CARDDelete(chan, fileName), callback);
}

s32 CARDFastDelete(s32 chan, s32 fileNo) {
    return internal::fastDelete(chan, fileNo);
}

s32 CARDFastDeleteAsync(s32 chan, s32 fileNo, CARDCallback callback) {
    return internal::invokeAsync(chan, CARDFastDelete(chan, fileNo), callback);
}
