#include "rainfall/mem/card.hpp"
#include <dolphin/card.h>

namespace card = rainfall::card;

s32 CARDCreate(
    s32 chan,
    const char* fileName,
    u32 size,
    CARDFileInfo* fileInfo
) {
    if (!fileName || !fileInfo)
        return CARD_RESULT_FATAL_ERROR;

    const int fileNo = card::AllocateFileSlot();
    if (fileNo < 0)
        return CARD_RESULT_FATAL_ERROR;

    card::File* file = card::GetFile(fileNo);

    const card::Result result =
        card::GetBackend().create(
            chan,
            fileName,
            static_cast<size_t>(size),
            *file
        );

    if (result != card::Result::Ok) {
        card::FreeFileSlot(fileNo);
        return card::TranslateResult(result);
    }

    fileInfo->chan = chan;
    fileInfo->fileNo = fileNo;
    fileInfo->offset = 0;
    fileInfo->length = static_cast<s32>(file->size);

    return CARD_RESULT_READY;
}

s32 CARDCreateAsync(s32 chan, const char* fileName, u32 size, CARDFileInfo* fileInfo,
                    CARDCallback callback) {
    const s32 result = CARDCreate(chan, fileName, size, fileInfo);

    // synchronous
    if (callback)
        callback(fileInfo ? fileInfo->chan : -1, result);

    return result;
}
