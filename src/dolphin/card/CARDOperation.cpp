#include <cstring>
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

    return card::TranslateResult(result);
}

s32 CARDWriteAsync(
    CARDFileInfo* fileInfo,
    const void* addr,
    s32 length,
    s32 offset,
    CARDCallback callback
) {
    const s32 result = CARDWrite(fileInfo, addr, length, offset);

    if (fileInfo) {
        card::SetLastTransferLength(
            fileInfo->chan,
            result == CARD_RESULT_READY ? static_cast<size_t>(length) : 0
        );
    }

    // synchronous
    if (callback)
        callback(fileInfo ? fileInfo->chan : -1, result);

    return result;
}

s32 CARDRename(s32 chan, const char* old, const char* new_)
{
    if (!old || !new_)
        return CARD_RESULT_FATAL_ERROR;

    if (old[0] == 0 || new_[0] == 0 ||
        old[0] == static_cast<char>(0xFF) || new_[0] == static_cast<char>(0xFF))
        return CARD_RESULT_FATAL_ERROR;

    if (std::strlen(old) > CARD_FILENAME_MAX || std::strlen(new_) > CARD_FILENAME_MAX)
        return CARD_RESULT_NAMETOOLONG;

    const card::Result result =
        card::GetBackend().rename(chan, old, new_);

    return card::TranslateResult(result);
}

s32 CARDRenameAsync(s32 chan, const char* old, const char* new_, CARDCallback callback)
{
    const s32 result = CARDRename(chan, old, new_);

    if (callback)
        callback(chan, result);

    return result;
}

s32 CARDGetXferredBytes(s32 chan)
{
    if (chan < 0 || chan >= 2)
        return 0;

    return static_cast<s32>(card::GetLastTransferLength(chan));
}
