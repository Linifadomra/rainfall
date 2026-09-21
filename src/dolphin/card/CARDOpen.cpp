#include "rainfall/mem/card.hpp"
#include <dolphin/card.h>

namespace card = rainfall::card;

s32 CARDOpen(
    s32 chan,
    const char* fileName,
    CARDFileInfo* fileInfo
) {
    if (!fileName || !fileInfo)
        return CARD_RESULT_FATAL_ERROR;

    const int fileNo = card::AllocateFileSlot();

    if (fileNo < 0)
        return CARD_RESULT_FATAL_ERROR;

    card::File* file =
        card::GetFile(fileNo);

    const card::Result result =
        card::GetBackend().open(
            chan,
            fileName,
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

s32 CARDClose(CARDFileInfo* fileInfo) {
    if (!fileInfo)
        return CARD_RESULT_FATAL_ERROR;

    card::File* file = card::GetFile(fileInfo->fileNo);
    if (!file)
        return CARD_RESULT_FATAL_ERROR;

    const card::Result result =
        card::GetBackend().close(*file);

    card::FreeFileSlot(fileInfo->fileNo);

    if (result != card::Result::Ok)
        return card::TranslateResult(result);

    return CARD_RESULT_READY;
}

s32 CARDRead(CARDFileInfo* fileInfo, void* buf, s32 length, s32 offset) {
    if (!fileInfo || !buf || length < 0 || offset < 0)
        return CARD_RESULT_FATAL_ERROR;

    card::File* file = card::GetFile(fileInfo->fileNo);
    if (!file)
        return CARD_RESULT_FATAL_ERROR;

    const card::Result result =
        card::GetBackend().read(
            *file,
            buf,
            static_cast<size_t>(length),
            static_cast<size_t>(offset)
        );

    return card::TranslateResult(result);
}
