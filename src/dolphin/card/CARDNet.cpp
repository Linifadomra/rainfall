#include "rainfall/mem/card.hpp"
#include <dolphin/card.h>

namespace card = rainfall::card;

s32 CARDGetSerialNo(s32 chan, u64* serialNo) {
    if (!serialNo)
        return CARD_RESULT_FATAL_ERROR;

    card::CardInfo info;

    const card::Result result =
        card::GetBackend().probe(chan, info);

    if (result != card::Result::Ok)
        return card::TranslateResult(result);

    *serialNo = info.serialNumber;
    return CARD_RESULT_READY;
}
