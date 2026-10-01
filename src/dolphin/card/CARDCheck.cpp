#include "rainfall/mem/card.hpp"
#include <dolphin/card.h>

namespace card = rainfall::card;

s32 CARDCheck(s32 chan) {
    card::CardInfo info;

    const card::Result result =
        card::GetBackend().probe(chan, info);

    return card::TranslateResult(result);
}

s32 CARDCheckAsync(s32 chan, CARDCallback callback)
{
    const s32 result = CARDCheck(chan);

    if (callback)
        callback(chan, result);

    return result;
}
