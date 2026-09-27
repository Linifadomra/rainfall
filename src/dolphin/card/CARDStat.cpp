#include "rainfall/mem/card.hpp"
#include <dolphin/card.h>
#include <string.h>

namespace card = rainfall::card;

s32 CARDGetStatus(s32 chan, s32 fileNo, CARDStat* stat)
{
	(void)chan;

	if (!stat)
		return CARD_RESULT_FATAL_ERROR;

	card::File* file = card::GetFile(fileNo);
	if (!file || !file->IsOpen())
		return CARD_RESULT_NOFILE;

	memset(stat, 0, sizeof(CARDStat));

	if (!file->cardName.empty()) {
		strncpy(stat->fileName, file->cardName.c_str(), CARD_FILENAME_MAX - 1);
	}

	stat->length = static_cast<u32>(file->size);
	stat->time = file->time;
	memcpy(stat->gameName, file->gameName, sizeof(stat->gameName));
	memcpy(stat->company, file->company, sizeof(stat->company));
	stat->bannerFormat = file->bannerFormat;
	stat->iconAddr = file->iconAddr;
	stat->iconFormat = file->iconFormat;
	stat->iconSpeed = file->iconSpeed;
	stat->commentAddr = file->commentAddr;

	return CARD_RESULT_READY;
}

s32 CARDSetStatus(s32 chan, s32 fileNo, CARDStat* stat)
{
	(void)chan;

	if (!stat)
		return CARD_RESULT_FATAL_ERROR;

	card::File* file = card::GetFile(fileNo);
	if (!file || !file->IsOpen())
		return CARD_RESULT_NOFILE;

	memcpy(file->gameName, stat->gameName, sizeof(file->gameName));
	memcpy(file->company, stat->company, sizeof(file->company));
	file->bannerFormat = stat->bannerFormat;
	file->iconAddr = stat->iconAddr;
	file->iconFormat = stat->iconFormat;
	file->iconSpeed = stat->iconSpeed;
	file->commentAddr = stat->commentAddr;
	if (stat->time)
		file->time = stat->time;
	file->dirty = true;

	return CARD_RESULT_READY;
}

s32 CARDSetStatusAsync(
    s32 chan,
    s32 fileNo,
    CARDStat* stat,
    CARDCallback callback
) {
    const s32 result = CARDSetStatus(chan, fileNo, stat);

    if (callback)
        callback(chan, result);

    return result;
}
