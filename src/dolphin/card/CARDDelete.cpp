#include "rainfall/mem/card.hpp"
#include <dolphin/card.h>

namespace card = rainfall::card;

s32 CARDDelete(s32 chan, const char* fileName) {
    if (!fileName)
        return CARD_RESULT_FATAL_ERROR;

    const card::Result result =
        card::GetBackend().remove(chan, fileName);

    return card::TranslateResult(result);
}

s32 CARDFormat(s32 chan) {
    const card::Result result =
        card::GetBackend().format(chan);

    return card::TranslateResult(result);
}
