#include "rainfall/mem/card.hpp"
#include <dolphin/card.h>

namespace card = rainfall::card;

s32 CARDMount(s32 chan, void* workArea, CARDCallback detachCallback) {
    (void)workArea;
    (void)detachCallback;

    const card::Result result =
        card::GetBackend().mount(chan);

    return card::TranslateResult(result);
}

s32 CARDMountAsync(
    s32 chan,
    void* workArea,
    CARDCallback detachCallback,
    CARDCallback attachCallback
) {
    const s32 result = CARDMount(chan, workArea, detachCallback);

    if (attachCallback)
        attachCallback(chan, result);

    return result;
}

s32 CARDUnmount(s32 chan) {
    const card::Result result =
        card::GetBackend().unmount(chan);

    return card::TranslateResult(result);
}

s32 CARDProbeEx(s32 chan, s32* memSize, s32* sectorSize) {
    card::CardInfo info;

    const card::Result result =
        card::GetBackend().probe(chan, info);

    if (result != card::Result::Ok)
        return card::TranslateResult(result);

    if (memSize) *memSize = static_cast<s32>(info.capacityBytes);
    if (sectorSize) *sectorSize = static_cast<s32>(info.sectorSizeBytes);

    return CARD_RESULT_READY;
}

int CARDProbe(s32 chan) {
    card::CardInfo info;

    const card::Result result =
        card::GetBackend().probe(chan, info);

    return result == card::Result::Ok ? 1 : 0;
}
