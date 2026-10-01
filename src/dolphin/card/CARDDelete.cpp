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

s32 CARDDeleteAsync(s32 chan, const char* fileName, CARDCallback callback)
{
    const s32 result = CARDDelete(chan, fileName);

    if (callback)
        callback(chan, result);

    return result;
}

s32 CARDFormat(s32 chan) {
    const card::Result result =
        card::GetBackend().format(chan);

    return card::TranslateResult(result);
}

s32 CARDFormatAsync(s32 chan, CARDCallback callback)
{
    const s32 result = CARDFormat(chan);

    if (callback)
        callback(chan, result);

    return result;
}
