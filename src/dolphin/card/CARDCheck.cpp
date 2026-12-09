#include "rainfall/mem/card.hpp"
#include <dolphin/card.h>

namespace card = rainfall::card;

s32 CARDCheck(s32 chan) {
    card::CardInfo info;

    const card::Result result =
        card::GetBackend().probe(chan, info);

    return card::translateResult(result);
}
