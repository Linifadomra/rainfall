#include "__card.hpp"

namespace internal = rainfall::card::internal;

BOOL CARDProbe(s32 chan) {
    return CARDProbeEx(chan, nullptr, nullptr) == CARD_RESULT_READY ? TRUE : FALSE;
}

s32 CARDProbeEx(s32 chan, s32* memSize, s32* sectorSize) {
    return internal::probeEx(chan, memSize, sectorSize);
}

s32 CARDMount(s32 chan, void* workArea, CARDCallback detachCallback) {
    (void)workArea;
    return internal::mount(chan, detachCallback);
}

s32 CARDMountAsync(s32 chan, void* workArea, CARDCallback detachCallback, CARDCallback attachCallback) {
    return internal::invokeAsync(chan, CARDMount(chan, workArea, detachCallback), attachCallback);
}

s32 CARDUnmount(s32 chan) {
    return internal::unmount(chan);
}
