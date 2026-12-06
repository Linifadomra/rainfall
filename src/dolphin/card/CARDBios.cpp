#include "rainfall/mem/card.hpp"
#include <dolphin/card.h>

namespace card = rainfall::card;

s32 CARDFreeBlocks(s32 chan, s32* byteNotUsed, s32* filesNotUsed) {
    card::CardInfo info;

    const card::Result result =
        card::GetBackend().probe(chan, info);

    if (result != card::Result::Ok)
        return card::translateResult(result);

    if (byteNotUsed) *byteNotUsed = static_cast<s32>(info.freeBytes);
    if (filesNotUsed) *filesNotUsed = static_cast<s32>(info.freeFiles);

    return CARD_RESULT_READY;
}

s32 CARDGetResultCode(s32 chan) {
    (void)chan;
    // All backend operations are synchronous on PC
    return CARD_RESULT_READY;
}

s32 CARDGetSectorSize(s32 chan, u32* size) {
    if (!size)
        return CARD_RESULT_FATAL_ERROR;

    card::CardInfo info;

    const card::Result result =
        card::GetBackend().probe(chan, info);

    if (result != card::Result::Ok)
        return card::translateResult(result);

    *size = static_cast<u32>(info.sectorSizeBytes);
    return CARD_RESULT_READY;
}
