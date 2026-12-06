#include "rainfall/mem/card.hpp"
#include <dolphin/card.h>

namespace card = rainfall::card;

s32 CARDWrite(CARDFileInfo* fileInfo, const void* addr, s32 length, s32 offset) {
    if (!fileInfo || !addr || length < 0 || offset < 0)
        return CARD_RESULT_FATAL_ERROR;

    card::File* file = card::GetFile(fileInfo->fileNo);
    if (!file)
        return CARD_RESULT_FATAL_ERROR;

    const card::Result result =
        card::GetBackend().write(
            *file,
            addr,
            static_cast<size_t>(length),
            static_cast<size_t>(offset)
        );

    return card::translateResult(result);
}
